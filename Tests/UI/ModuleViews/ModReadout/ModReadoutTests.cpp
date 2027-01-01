// Concern: what a modulation source says it moves (docs/layout/visualizers.md#what-a-source-moves): the value equals
// the one the knob really reaches, with its unit, and the card button, panel and Escape behave.
#include "../../Graph/GraphEditor/GraphEditorTestHelpers.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ADSRModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/VCAModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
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
