// Concern: what a modulation source says it moves (docs/layout/visualizers.md#what-a-source-moves): the value equals
// the one the knob really reaches, with its unit, and the card button, panel and Escape behave.
#include "../../Graph/GraphEditor/GraphEditorTestHelpers.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ADSRModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/MacroControlModule.h"
#include "Modules/MacroOutletModule.h"
#include "Modules/VCAModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModDot/ModDotPanelFrame.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/ModuleViews/ModCurve/ModCurveEditTarget.h"
#include "UI/ModuleViews/ModCurve/ModCurveWindow.h"
#include "UI/ModuleViews/ModReadout/ModReadoutPanel.h"
#include "UI/ModuleViews/ModReadout/ModReadoutTrigger.h"

#include <gtest/gtest.h>

namespace {

using synth::ui::ModReadoutQuery;
using synth::ui::ModReadoutRow;
using NodeID = juce::AudioProcessorGraph::NodeID;

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;

struct Rig {
    AudioEngine engine;
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;
    NodeID lfoId, otherLfoId, filterId, vcaId;
    std::unique_ptr<synth::ui::ModReadoutPanel> panel;

    Rig() {
        engine.setAudioDeviceDisabled(true); // this test renders the graph by hand
        engine.initialise();
        engine.getGraph().clear();
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        lfoId = add(std::make_unique<LFOModule>(), 40, 40);
        otherLfoId = add(std::make_unique<LFOModule>(), 40, 600);
        filterId = add(std::make_unique<FilterModule>(), 600, 40);
        vcaId = add(std::make_unique<VCAModule>(), 600, 600);
        engine.updateModuleNames();
        editor->setSize(1400, 1400);
        synth::ui::test_hooks::modReadoutLauncherForTest() = [this](std::unique_ptr<synth::ui::ModReadoutPanel> made) {
            panel = std::move(made);
        };
        refresh();
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, 2, kRate, kBlock);
        graph.prepareToPlay(kRate, kBlock);
    }
    ~Rig() {
        synth::ui::test_hooks::modReadoutLauncherForTest() = nullptr;
        panel.reset();
        editor.reset();
        engine.shutdown();
    }

    NodeID add(std::unique_ptr<juce::AudioProcessor> processor, int x, int y) {
        auto node = engine.getGraph().addNode(std::move(processor));
        node->properties.set("x", x);
        node->properties.set("y", y);
        return node->nodeID;
    }
    ModuleBase& module(NodeID id) {
        return *dynamic_cast<ModuleBase*>(engine.getGraph().getNodeForId(id)->getProcessor());
    }
    juce::RangedAudioParameter& param(NodeID id, const juce::String& paramId) {
        return *dynamic_cast<juce::RangedAudioParameter*>(findParameterByID(&module(id), paramId));
    }
    int channel(NodeID id, const juce::String& paramId) {
        for (const auto& t : module(id).getModulationTargets())
            if (t.paramId == paramId)
                return t.channelIndex;
        return -1;
    }
    NodeID cable(NodeID from, NodeID to, const juce::String& paramId) {
        const auto atten = engine.addModRouting(from, 0, to, channel(to, paramId));
        refresh();
        return atten;
    }
    void refresh() {
        editor->updateComponents();
        sizeModuleComponents(*editor);
        editor->timerCallback();
    }
    // Runs the whole graph, then lets the editor see the new readings.
    void process(int blocks = 4) {
        juce::AudioBuffer<float> buffer(2, kBlock);
        juce::MidiBuffer midi;
        for (int i = 0; i < blocks; ++i) {
            buffer.clear();
            engine.getGraph().processBlock(buffer, midi);
        }
        editor->timerCallback();
    }
    std::vector<ModReadoutRow> rows(NodeID source) {
        return synth::ui::modReadoutRows(*editor, ModReadoutQuery{source, {}});
    }
    // What the VCA's Level reads with the signal on its cables added to the knob: it publishes no value of its own.
    juce::String expectedLevel() {
        auto& level = param(vcaId, "gain");
        float sum = 0.0f;
        for (const auto& info : editor->getCachedModDisplayInfo())
            if (info.destNodeID == vcaId && !info.isBypassed)
                sum += info.modSignalValue;
        auto text = level.getText(juce::jlimit(0.0f, 1.0f, level.getValue() + sum), 64);
        if (level.getLabel().isNotEmpty() && !text.contains(level.getLabel()))
            text << " " << level.getLabel();
        return text;
    }
    bool hasMacroPort() {
        for (auto* node : engine.getGraph().getNodes())
            if (editor->getMacroController().nodeIsMacroPort(node->nodeID))
                return true;
        return false;
    }
    // The VCA's Level with `source`'s present sample added, as a direct cable does.
    float directLevel(NodeID source) {
        const float sum = param(vcaId, "gain").getValue() + module(source).getVisualBuffer()->latest();
        return juce::jlimit(0.0f, 1.0f, sum);
    }
    synth::ui::ModReadoutTrigger* button(NodeID id) {
        for (auto* c : editor->getModuleComponents())
            if (c != nullptr && c->getNodeId() == id)
                for (auto* child : c->getChildren())
                    if (auto* trigger = dynamic_cast<synth::ui::ModReadoutTrigger*>(child);
                        trigger != nullptr && trigger->isVisible())
                        return trigger;
        return nullptr;
    }
};

TEST(ModReadoutTests, CutoffReadsTheFiltersOwnPlayedValueInHertz) {
    Rig rig;
    rig.cable(rig.lfoId, rig.filterId, "cutoff");
    rig.process();

    const auto rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 1u);
    auto& filter = static_cast<FilterModule&>(rig.module(rig.filterId));
    auto& cutoff = rig.param(rig.filterId, "cutoff");
    EXPECT_EQ(rows[0].name, "Filter Cutoff");
    EXPECT_EQ(rows[0].value, cutoff.getText(cutoff.convertTo0to1(filter.getCurrentCutoff()), 64));
    EXPECT_TRUE(rows[0].value.endsWith("Hz")) << rows[0].value;
    EXPECT_NE(filter.getCurrentCutoff(), cutoff.convertFrom0to1(cutoff.getValue())) << "the cable moved nothing";
    EXPECT_FALSE(rows[0].resting);
}

TEST(ModReadoutTests, TwoSourcesBothCountAndTheOtherOneIsSaid) {
    Rig rig;
    rig.cable(rig.lfoId, rig.vcaId, "gain");
    rig.process();
    auto rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].value, rig.expectedLevel());
    EXPECT_EQ(rows[0].otherCables, 0);

    rig.cable(rig.otherLfoId, rig.vcaId, "gain");
    rig.process();
    rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].value, rig.expectedLevel()) << "the value leaves out a cable on the same knob";
    EXPECT_EQ(rows[0].otherCables, 1);
    EXPECT_EQ(synth::ui::modReadoutOtherCablesText(1), "with 1 other cable");
    EXPECT_EQ(synth::ui::modReadoutOtherCablesText(2), "with 2 other cables");
}

TEST(ModReadoutTests, ABypassedCableShowsTheRestingValueMarkedResting) {
    Rig rig;
    const auto atten = rig.cable(rig.lfoId, rig.vcaId, "gain");
    rig.engine.toggleModBypass(atten);
    rig.refresh();
    rig.process();

    const auto rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_TRUE(rows[0].resting);
    EXPECT_FLOAT_EQ(rows[0].position, rig.param(rig.vcaId, "gain").getValue());
}

TEST(ModReadoutTests, AnEnvelopeAtRestShowsTheKnobsOwnValueMarkedResting) {
    Rig rig;
    const auto adsr = rig.add(std::make_unique<ADSRModule>(), 40, 1000);
    rig.refresh();
    rig.cable(adsr, rig.vcaId, "gain");
    rig.process();

    const auto rows = rig.rows(adsr);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_TRUE(rows[0].resting);
    EXPECT_FLOAT_EQ(rows[0].position, rig.param(rig.vcaId, "gain").getValue());
}

TEST(ModReadoutTests, AHeldEnvelopeIsNotRestingAndReadsWhatTheFilterPlays) {
    Rig rig;
    const auto adsr = rig.add(std::make_unique<ADSRModule>(), 40, 1000);
    rig.refresh();
    rig.cable(adsr, rig.filterId, "resonance");
    juce::AudioBuffer<float> buffer(
        juce::jmax(2, rig.module(adsr).getTotalNumInputChannels(), rig.module(adsr).getTotalNumOutputChannels()),
        kBlock);
    buffer.clear();
    juce::MidiBuffer noteOn;
    noteOn.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
    rig.module(adsr).processBlock(buffer, noteOn);
    rig.process();

    const auto rows = rig.rows(adsr);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_FALSE(rows[0].resting);
    auto& resonance = rig.param(rig.filterId, "resonance");
    const float played = dynamic_cast<FilterModule&>(rig.module(rig.filterId)).getModulatedResonance();
    EXPECT_GT(resonance.convertTo0to1(played), resonance.getValue()) << "the held envelope adds to the knob";
    EXPECT_FLOAT_EQ(rows[0].position, resonance.convertTo0to1(played));
}

TEST(ModReadoutTests, TheCurveWindowsPanelIsAnchoredAtTheWindowsEdges) {
    Rig rig;
    const auto atten = rig.cable(rig.lfoId, rig.filterId, "cutoff");
    synth::ui::ModCurveWindowContent window(std::make_shared<synth::ui::ModCurveEditTarget>(*rig.editor, atten));
    auto* button = dynamic_cast<synth::ui::ModReadoutTrigger*>(window.findChildWithID("modReadoutButton"));
    ASSERT_NE(button, nullptr);
    ASSERT_TRUE(button->anchorArea != nullptr);
    EXPECT_EQ(button->anchorArea().getX(), window.getScreenBounds().getX());
    EXPECT_EQ(button->anchorArea().getRight(), window.getScreenBounds().getRight());
    button->toggle(false);
    ASSERT_NE(rig.panel, nullptr);
    EXPECT_EQ(rig.panel->getTitle(), "What this cable moves") << "the name a screen reader says";
}

TEST(ModReadoutTests, NoCableMeansNoRowsAndAGreyedButtonThatSaysWhy) {
    Rig rig;
    EXPECT_TRUE(rig.rows(rig.lfoId).empty());
    auto* button = rig.button(rig.lfoId);
    ASSERT_NE(button, nullptr);
    EXPECT_FALSE(button->isEnabled());
    EXPECT_EQ(button->getTooltip(), "Show What LFO 1 Moves: Connect a cable to use this");

    rig.cable(rig.lfoId, rig.filterId, "cutoff");
    EXPECT_TRUE(button->isEnabled());
}

TEST(ModReadoutTests, ADeletedDestinationLeavesTheListAndTheLastCableComesFirst) {
    Rig rig;
    rig.cable(rig.lfoId, rig.vcaId, "gain");
    rig.cable(rig.lfoId, rig.filterId, "cutoff");
    const auto rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 2u);
    EXPECT_EQ(rows[0].card, rig.filterId) << "the knob connected last comes first";

    rig.engine.getGraph().removeNode(rig.filterId);
    rig.refresh();
    const auto left = rig.rows(rig.lfoId);
    ASSERT_EQ(left.size(), 1u);
    EXPECT_EQ(left[0].card, rig.vcaId);
}

TEST(ModReadoutTests, TheButtonOpensAPanelThatFollowsTheCablesAndEscapeClosesIt) {
    Rig rig;
    rig.cable(rig.lfoId, rig.vcaId, "gain");
    auto* button = rig.button(rig.lfoId);
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->getWantsKeyboardFocus()) << "Tab reaches it once it has a cable";
    button->toggle(false);
    ASSERT_NE(rig.panel, nullptr);
    EXPECT_TRUE(button->isOpen());
    const auto cardBounds = button->getParentComponent()->getScreenBounds();
    EXPECT_EQ(button->anchorArea().getX(), cardBounds.getX()) << "a panel flipped left clears the card";
    EXPECT_EQ(button->anchorArea().getRight(), cardBounds.getRight());
    EXPECT_TRUE(rig.panel->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey))) << "Escape from a row";
    EXPECT_FALSE(button->isOpen());
    button->toggle(false);
    EXPECT_TRUE(button->getToggleState());
    ASSERT_EQ(rig.panel->rows().size(), 1u);

    rig.cable(rig.lfoId, rig.filterId, "cutoff"); // the canvas tick refreshes the open panel
    EXPECT_EQ(rig.panel->rows().size(), 2u);

    EXPECT_TRUE(button->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(button->isOpen());
    EXPECT_FALSE(button->getToggleState());
}

TEST(ModReadoutTests, ThePanelClosesWhenItsLastKnobGoes) {
    Rig rig;
    rig.cable(rig.lfoId, rig.vcaId, "gain");
    auto* button = rig.button(rig.lfoId);
    button->toggle(false);
    rig.engine.getGraph().removeNode(rig.vcaId);
    rig.refresh();
    EXPECT_FALSE(button->isOpen());
    EXPECT_FALSE(button->isEnabled());
}

TEST(ModReadoutTests, ADirectCableIsListedAndReadsTheSameValues) {
    Rig rig;
    auto& graph = rig.engine.getGraph();
    graph.addConnection({{rig.lfoId, 0}, {rig.filterId, rig.channel(rig.filterId, "cutoff")}});
    graph.addConnection({{rig.lfoId, 0}, {rig.vcaId, rig.channel(rig.vcaId, "gain")}});
    rig.refresh();
    rig.process();

    const auto rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 2u);
    auto& filter = static_cast<FilterModule&>(rig.module(rig.filterId));
    auto& cutoff = rig.param(rig.filterId, "cutoff");
    for (const auto& row : rows) {
        EXPECT_FALSE(row.resting);
        EXPECT_EQ(row.otherCables, 0);
        if (row.card == rig.filterId)
            EXPECT_EQ(row.value, cutoff.getText(cutoff.convertTo0to1(filter.getCurrentCutoff()), 64));
        else
            EXPECT_FLOAT_EQ(row.position, rig.directLevel(rig.lfoId));
    }
}

// The LFO's negative half takes the knob below its own setting: the reading keeps the sign.
TEST(ModReadoutTests, ADirectCableInItsNegativeHalfReadsBelowTheKnob) {
    Rig rig;
    auto& level = rig.param(rig.vcaId, "gain");
    level.setValueNotifyingHost(0.5f);
    rig.engine.getGraph().addConnection({{rig.lfoId, 0}, {rig.vcaId, rig.channel(rig.vcaId, "gain")}});
    rig.refresh();
    auto* buffer = rig.module(rig.lfoId).getVisualBuffer();
    for (int i = 0; i < 400 && !(buffer->latest() < -0.2f); ++i)
        rig.process(1);
    ASSERT_LT(buffer->latest(), -0.2f);

    const auto rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_LT(rows[0].position, level.getValue());
    EXPECT_FLOAT_EQ(rows[0].position, rig.directLevel(rig.lfoId));

    // The knob's ring reads the same sample; only the cable's glow keeps the unsigned peak.
    auto infos = rig.editor->getCachedModDisplayInfo();
    ASSERT_EQ(infos.size(), 1u);
    for (const auto& info : {rig.engine.getModulationDisplayInfo().front(), infos.front()}) {
        EXPECT_FLOAT_EQ(info.modSignalValue, buffer->latest());
        EXPECT_GE(info.modSignalPeak, -info.modSignalValue);
    }
    rig.engine.refreshModulationDisplayValues(infos);
    EXPECT_FLOAT_EQ(infos.front().modSignalValue, buffer->latest());
}

// A panel opened from a button in a dialog stays above it; one opened from an ordinary window does not float.
TEST(ModReadoutTests, APanelOpenedFromADialogStaysAboveIt) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere())
        GTEST_SKIP() << "needs native windows";
    const juce::ScopedValueSetter<bool> hidden(juce::ComponentPeer::hideWindowsForAutomation, true);
    for (const bool inDialog : {true, false}) {
        Rig rig;
        rig.cable(rig.lfoId, rig.vcaId, "gain");
        synth::ui::test_hooks::modReadoutLauncherForTest() = nullptr; // the real window
        std::unique_ptr<juce::Component> window;
        if (inDialog)
            window = std::make_unique<juce::DialogWindow>("Host", juce::Colours::black, false, false);
        else
            window = std::make_unique<juce::Component>();
        juce::Component content;
        synth::ui::ModReadoutTrigger trigger(*rig.editor, "readout");
        trigger.query = [&rig] { return ModReadoutQuery{rig.lfoId, {}}; };
        content.addAndMakeVisible(trigger);
        trigger.setBounds(10, 10, 28, 28);
        window->addAndMakeVisible(content);
        window->setBounds(100, 100, 200, 100);
        content.setBounds(0, 0, 200, 100);
        window->addToDesktop(juce::ComponentPeer::windowIsTemporary);

        trigger.toggle(false);
        auto& desktop = juce::Desktop::getInstance();
        synth::ui::ModDotPanelFrame* frame = nullptr;
        for (int i = 0; i < desktop.getNumComponents(); ++i)
            if (auto* found = dynamic_cast<synth::ui::ModDotPanelFrame*>(desktop.getComponent(i)))
                frame = found;
        ASSERT_NE(frame, nullptr);
        EXPECT_EQ(frame->isAlwaysOnTop(), inDialog);
        trigger.close();
        juce::MessageManager::getInstance()->runDispatchLoopUntil(400); // the frame fades, then deletes itself
    }
}

// A poly ADSR on the VCA's per-voice CV fan drives no knob; its cable to a shared knob is listed.
TEST(ModReadoutTests, APolyCableListsOnlyTheKnobsItDrives) {
    Rig rig;
    const auto adsr = rig.add(std::make_unique<ADSRModule>(), 40, 1000);
    for (const auto id : {adsr, rig.vcaId, rig.filterId})
        rig.param(id, "poly").setValueNotifyingHost(1.0f);
    auto& graph = rig.engine.getGraph();
    for (int voice = 0; voice < VCAModule::kNumVoices; ++voice)
        ASSERT_TRUE(graph.addConnection({{adsr, voice}, {rig.vcaId, VCAModule::kPolyCVBase + voice}}));
    rig.refresh();
    const auto& routings = rig.editor->getCachedModRoutings();
    ASSERT_TRUE(std::any_of(routings.begin(), routings.end(),
                            [](const auto& r) { return r.kind == ModulationRoutingKind::PolyBus; }));
    EXPECT_TRUE(rig.rows(adsr).empty());
    auto* button = rig.button(adsr);
    ASSERT_NE(button, nullptr);
    EXPECT_FALSE(button->isEnabled());
    EXPECT_TRUE(button->getTooltip().endsWith("No knob to show: these cables drive no knob")) << button->getTooltip();

    graph.addConnection({{adsr, 0}, {rig.filterId, rig.channel(rig.filterId, "resonance")}});
    rig.refresh();
    const auto rows = rig.rows(adsr);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].name, "Filter Resonance");
}

// A knob inside a Macro is reached through the Macro's port: the row names the knob, never the port.
TEST(ModReadoutTests, ACableIntoAMacroNamesTheKnobBehindThePort) {
    for (const bool direct : {false, true}) {
        Rig rig;
        auto& graph = rig.engine.getGraph();
        if (direct)
            graph.addConnection({{rig.lfoId, 0}, {rig.vcaId, rig.channel(rig.vcaId, "gain")}});
        else
            rig.cable(rig.lfoId, rig.vcaId, "gain");
        rig.refresh();
        rig.editor->setSelectedNodes({rig.filterId, rig.vcaId});
        rig.editor->getMacroController().groupSelectionIntoMacro(true);
        rig.refresh();
        rig.process();
        ASSERT_TRUE(rig.hasMacroPort()) << "the group spliced no port";

        const auto rows = rig.rows(rig.lfoId);
        ASSERT_EQ(rows.size(), 1u) << "direct " << (int)direct;
        EXPECT_EQ(rows[0].card, rig.vcaId) << "direct " << (int)direct;
        EXPECT_EQ(rows[0].otherCables, 0) << "direct " << (int)direct;
        if (direct) {
            EXPECT_NE(rig.module(rig.lfoId).getVisualBuffer()->latest(), 0.0f);
            EXPECT_FLOAT_EQ(rows[0].position, rig.directLevel(rig.lfoId));
        }
    }
}

TEST(ModReadoutTests, ADirectCableOutOfAMacroBelongsToTheSourceInside) {
    Rig rig;
    auto& graph = rig.engine.getGraph();
    graph.addConnection({{rig.lfoId, 0}, {rig.filterId, rig.channel(rig.filterId, "cutoff")}});
    rig.refresh();
    rig.editor->setSelectedNodes({rig.lfoId, rig.otherLfoId});
    rig.editor->getMacroController().groupSelectionIntoMacro(true);
    rig.refresh();
    rig.process();
    ASSERT_TRUE(rig.hasMacroPort()) << "the group spliced no port";

    const auto rows = rig.rows(rig.lfoId);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_EQ(rows[0].name, "Filter Cutoff");
    EXPECT_EQ(rows[0].otherCables, 0);
}

// Regression test for FRO3619: a knob's ring stood still when its cable came through a Macro port.
// What the ring on the VCA's Level draws: the knob plus the cached reading, before and after a display frame.
void expectRingMatchesPanel(Rig& rig, NodeID source, const juce::String& what) {
    const auto rows = rig.rows(source);
    ASSERT_EQ(rows.size(), 1u) << what;
    const float base = rig.param(rig.vcaId, "gain").getValue();
    auto infos = rig.editor->getCachedModDisplayInfo();
    int drawn = 0;
    for (auto& info : infos) {
        if (info.destNodeID != rig.vcaId)
            continue;
        ++drawn;
        EXPECT_NE(info.modSignalValue, 0.0f) << what;
        EXPECT_FLOAT_EQ(juce::jlimit(0.0f, 1.0f, base + info.modSignalValue), rows[0].position) << what;
        const float cached = info.modSignalValue;
        info.modSignalValue = 0.0f;
        std::vector<ModulationDisplayInfo> one{info};
        rig.engine.refreshModulationDisplayValues(one);
        EXPECT_FLOAT_EQ(one[0].modSignalValue, cached) << what << ": a display frame loses the reading";
    }
    EXPECT_EQ(drawn, 1) << what;
}

// Runs until `source` is well off zero on the side of `sign`, so a still ring cannot pass.
void runToSwing(Rig& rig, NodeID source, float sign) {
    auto* buffer = rig.module(source).getVisualBuffer();
    for (int i = 0; i < 400 && !(buffer->latest() * sign > 0.2f); ++i)
        rig.process(1);
    ASSERT_GT(buffer->latest() * sign, 0.2f);
}

// Lists `port` on a macro of its own, which is how the panel knows a port.
void listAsPort(Rig& rig, NodeID port) {
    const juce::String uuid = juce::Uuid().toString();
    rig.engine.getGraph().getNodeForId(port)->properties.set("uuid", uuid);
    synth::Macro macro;
    macro.name = "Box";
    macro.members = {uuid};
    synth::MacroPort entry;
    entry.nodeUuid = uuid;
    macro.ports = {entry};
    rig.editor->getMacros().add(macro);
}

// `source` through `ports` Macro ports in a row into the VCA's Level.
void cableThroughPorts(Rig& rig, NodeID source, int ports) {
    auto& graph = rig.engine.getGraph();
    NodeID from = source;
    for (int i = 0; i < ports; ++i) {
        const auto port = rig.add(std::make_unique<MacroOutletModule>(), 300, 900 + i * 200);
        listAsPort(rig, port);
        ASSERT_TRUE(graph.addConnection({{from, 0}, {port, 0}}));
        from = port;
    }
    ASSERT_TRUE(graph.addConnection({{from, 0}, {rig.vcaId, rig.channel(rig.vcaId, "gain")}}));
    graph.prepareToPlay(kRate, kBlock);
    rig.refresh();
}

TEST(ModRingThroughPortTests, ADirectCableThroughOneOrTwoPortsMovesTheRingBothWays) {
    for (const int ports : {1, 2})
        for (const float sign : {1.0f, -1.0f}) {
            Rig rig;
            rig.param(rig.vcaId, "gain").setValueNotifyingHost(0.5f);
            cableThroughPorts(rig, rig.lfoId, ports);
            runToSwing(rig, rig.lfoId, sign);
            expectRingMatchesPanel(rig, rig.lfoId, juce::String(ports) + " ports, sign " + juce::String(sign));
            EXPECT_FLOAT_EQ(rig.rows(rig.lfoId).front().position, rig.directLevel(rig.lfoId));
        }
}

TEST(ModRingThroughPortTests, GroupingEitherEndIntoAMacroKeepsTheRingMoving) {
    for (const bool sourceInside : {false, true})
        for (const bool direct : {false, true}) {
            Rig rig;
            rig.param(rig.vcaId, "gain").setValueNotifyingHost(0.5f);
            if (direct)
                rig.engine.getGraph().addConnection({{rig.lfoId, 0}, {rig.vcaId, rig.channel(rig.vcaId, "gain")}});
            else
                rig.cable(rig.lfoId, rig.vcaId, "gain");
            rig.refresh();
            if (sourceInside)
                rig.editor->setSelectedNodes({rig.lfoId, rig.otherLfoId});
            else
                rig.editor->setSelectedNodes({rig.filterId, rig.vcaId});
            rig.editor->getMacroController().groupSelectionIntoMacro(true);
            rig.refresh();
            ASSERT_TRUE(rig.hasMacroPort()) << "the group spliced no port";
            runToSwing(rig, rig.lfoId, 1.0f);
            expectRingMatchesPanel(rig, rig.lfoId,
                                   "source inside " + juce::String((int)sourceInside) + ", direct " +
                                       juce::String((int)direct));
            if (direct)
                EXPECT_FLOAT_EQ(rig.rows(rig.lfoId).front().position, rig.directLevel(rig.lfoId));
        }
}

// An attenuverter ahead of the port: the ring reads what the attenuverter sends, with its amount.
TEST(ModRingThroughPortTests, AnAttenuverterAheadOfThePortGivesTheRingItsOwnReading) {
    Rig rig;
    rig.param(rig.vcaId, "gain").setValueNotifyingHost(0.5f);
    auto& graph = rig.engine.getGraph();
    const auto atten = rig.cable(rig.lfoId, rig.vcaId, "gain");
    rig.param(atten, "amount").setValueNotifyingHost(0.8f);
    const auto port = rig.add(std::make_unique<MacroOutletModule>(), 300, 900);
    listAsPort(rig, port);
    const int gain = rig.channel(rig.vcaId, "gain");
    graph.removeConnection({{atten, 0}, {rig.vcaId, gain}});
    ASSERT_TRUE(graph.addConnection({{atten, 0}, {port, 0}}));
    ASSERT_TRUE(graph.addConnection({{port, 0}, {rig.vcaId, gain}}));
    graph.prepareToPlay(kRate, kBlock);
    rig.refresh();
    runToSwing(rig, rig.lfoId, 1.0f);
    expectRingMatchesPanel(rig, rig.lfoId, "attenuverter then port");
    for (const auto& info : rig.editor->getCachedModDisplayInfo())
        if (info.destNodeID == rig.vcaId) {
            EXPECT_EQ(info.attenuverterNodeID.uid, 0u) << "the cable is not the chain itself";
            EXPECT_NEAR(info.amount, 0.6f, 1.0e-4f);
        }
}

TEST(ModRingThroughPortTests, APlainAttenuverterCableStillReadsItsAttenuverter) {
    Rig rig;
    const auto atten = rig.cable(rig.lfoId, rig.vcaId, "gain");
    runToSwing(rig, rig.lfoId, 1.0f);
    const auto& infos = rig.editor->getCachedModDisplayInfo();
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_EQ(infos[0].attenuverterNodeID, atten);
    EXPECT_EQ(infos[0].readingNodeID.uid, 0u);
    expectRingMatchesPanel(rig, rig.lfoId, "plain attenuverter");
}

// A poly port takes one cable per voice from the same module: the walk follows the voice's own cable.
TEST(ModRingThroughPortTests, APolyCableThroughAPortTakesTheSourcesPolarity) {
    Rig rig;
    const auto adsr = rig.add(std::make_unique<ADSRModule>(), 40, 1000);
    const auto port = rig.add(std::make_unique<MacroOutletModule>(), 300, 900);
    for (const auto id : {adsr, rig.vcaId})
        rig.param(id, "poly").setValueNotifyingHost(1.0f);
    dynamic_cast<MacroOutletModule&>(rig.module(port)).setPortShape(MacroPortShape::Poly, VCAModule::kNumVoices);
    auto& graph = rig.engine.getGraph();
    for (int voice = 0; voice < VCAModule::kNumVoices; ++voice) {
        ASSERT_TRUE(graph.addConnection({{adsr, voice}, {port, voice}}));
        ASSERT_TRUE(graph.addConnection({{port, voice}, {rig.vcaId, VCAModule::kPolyCVBase + voice}}));
    }
    rig.refresh();

    const auto& infos = rig.editor->getCachedModDisplayInfo();
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_FALSE(infos[0].sourceBipolar);
}

// A port fed by two modules has no one source: it keeps the port's own polarity.
TEST(ModRingThroughPortTests, APortFedByTwoSourcesIsNotLookedThrough) {
    Rig rig;
    const auto adsr = rig.add(std::make_unique<ADSRModule>(), 40, 1000);
    const auto other = rig.add(std::make_unique<ADSRModule>(), 40, 1200);
    cableThroughPorts(rig, adsr, 1);
    auto& graph = rig.engine.getGraph();
    NodeID port;
    for (auto* node : graph.getNodes())
        if (dynamic_cast<MacroOutletModule*>(node->getProcessor()) != nullptr)
            port = node->nodeID;
    ASSERT_TRUE(graph.addConnection({{other, 0}, {port, 0}}));
    rig.refresh();
    const auto& infos = rig.editor->getCachedModDisplayInfo();
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_TRUE(infos[0].sourceBipolar);
}

// One knob of a Macros bank through a port reads that knob, not another one, and its polarity.
TEST(ModRingThroughPortTests, AMacrosKnobThroughAPortReadsThatKnob) {
    Rig rig;
    rig.param(rig.vcaId, "gain").setValueNotifyingHost(0.0f);
    const auto bank = rig.add(std::make_unique<MacroControlModule>(), 40, 1000);
    rig.param(bank, "macro1").setValueNotifyingHost(0.2f);
    rig.param(bank, "macro3").setValueNotifyingHost(0.9f);
    const auto port = rig.add(std::make_unique<MacroOutletModule>(), 300, 900);
    listAsPort(rig, port);
    auto& graph = rig.engine.getGraph();
    ASSERT_TRUE(graph.addConnection({{bank, 2}, {port, 0}}));
    ASSERT_TRUE(graph.addConnection({{port, 0}, {rig.vcaId, rig.channel(rig.vcaId, "gain")}}));
    graph.prepareToPlay(kRate, kBlock);
    rig.refresh();
    rig.process(40);

    const auto& infos = rig.editor->getCachedModDisplayInfo();
    ASSERT_EQ(infos.size(), 1u);
    EXPECT_NEAR(infos[0].modSignalValue, 0.9f, 1.0e-3f);
    EXPECT_FALSE(infos[0].sourceBipolar);
    const auto rows = rig.rows(bank);
    ASSERT_EQ(rows.size(), 1u);
    EXPECT_NEAR(rows[0].position, 0.9f, 1.0e-3f);
}

// A bypassed port still passes its signal, so the ring behind it keeps moving.
TEST(ModRingThroughPortTests, ABypassedPortKeepsTheRingMoving) {
    Rig rig;
    rig.param(rig.vcaId, "gain").setValueNotifyingHost(0.5f);
    cableThroughPorts(rig, rig.lfoId, 1);
    for (auto* node : rig.engine.getGraph().getNodes())
        if (auto* port = dynamic_cast<MacroOutletModule*>(node->getProcessor()))
            port->setBypassed(true);
    for (const float sign : {1.0f, -1.0f}) {
        runToSwing(rig, rig.lfoId, sign);
        expectRingMatchesPanel(rig, rig.lfoId, "bypassed port, sign " + juce::String(sign));
        EXPECT_FLOAT_EQ(rig.rows(rig.lfoId).front().position, rig.directLevel(rig.lfoId));
    }
}

TEST(ModReadoutTests, TheButtonsOwnTooltipStepsAsideWhileItsPanelIsOpen) {
    Rig rig;
    rig.cable(rig.lfoId, rig.vcaId, "gain");
    auto* button = rig.button(rig.lfoId);
    ASSERT_NE(button, nullptr);
    const auto tip = button->getTooltip();
    ASSERT_TRUE(tip.isNotEmpty());

    // A tip already up when the panel opens goes with it.
    juce::Component window, content;
    window.setSize(400, 400);
    content.setSize(400, 400);
    window.addAndMakeVisible(content);
    content.addAndMakeVisible(*rig.editor);
    synth::ui::AppTooltipWindow tips(&content); // not the top level: the main component owns its window's tip
    tips.setAppInFrontForTest(true);
    tips.displayTip({10, 10}, tip);
    ASSERT_TRUE(tips.isVisible());

    button->toggle(false);
    EXPECT_FALSE(tips.isVisible());
    EXPECT_TRUE(button->getTooltip().isEmpty());
    EXPECT_TRUE(tips.getTipFor(*button).isEmpty()) << "resting on the button brings no tip back";

    button->toggle(false);
    EXPECT_EQ(button->getTooltip(), tip);
    content.removeChildComponent(rig.editor.get());
}

// The estimate that places cards must equal the height the card gets: the Shape row button takes no height.
TEST(ModReadoutTests, TheShapeRowButtonChangesNoCardHeightAndClearsTheSelector) {
    Rig rig;
    auto* button = rig.button(rig.lfoId);
    ASSERT_NE(button, nullptr);
    auto* card = dynamic_cast<ModuleComponent*>(button->getParentComponent());
    ASSERT_NE(card, nullptr);
    const auto g = synth::cardbody::BodyGeometry::forCardWidth(card->getWidth());
    EXPECT_EQ(card->getCardBody()->layout(100, g, false), card->getCardBody()->layout(100, g, true));
    card->resized(); // the apply above used its own y
    EXPECT_TRUE(card->getLocalBounds().contains(button->getBounds()));
    for (auto* child : card->getChildren())
        if (child != button && child->isVisible() && dynamic_cast<juce::ComboBox*>(child) != nullptr)
            EXPECT_FALSE(child->getBounds().intersects(button->getBounds().reduced(4))) << child->getTitle();
}

} // namespace
