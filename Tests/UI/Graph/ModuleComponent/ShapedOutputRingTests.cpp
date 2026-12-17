// Concern: the thin ring round an output jack whose curves are bent (docs/layout/cables.md#shaped-outputs): which
// outputs wear it, that it fades, what its hover says, where it sits against the card, the keyboard path to a jack and
// the "All cables" row of a Macros output. Pixel checks use the software renderer.
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../ModDot/ModDotTestFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/MacroControlModule.h"
#include "UI/Graph/GraphEditor/GraphEditorShapedOutputs.h"
#include "UI/Graph/JackInset.h"
#include "UI/Graph/ModuleComponent/PolarityJackMark.h"
#include "UI/Graph/ModuleComponent/ShapedOutputRing.h"
#include "UI/Graph/PortPanel/PortAllCablesRow.h"
#include "UI/Graph/PortPanel/PortConnectionsPanel.h"
#include "UI/Graph/PortPanel/PortPanelController.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/ModCurve/ModCurvePopover.h"

namespace {

const juce::KeyPress kTab(juce::KeyPress::tabKey);
const juce::KeyPress kReturn(juce::KeyPress::returnKey);
const juce::KeyPress kEscape(juce::KeyPress::escapeKey);

juce::Image paintCard(ModuleComponent& card) {
    juce::Image image(juce::Image::ARGB, card.getWidth(), card.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    card.paintEntireComponent(g, false);
    return image;
}

// How many pixels differ between two paintings of a card inside `area`.
int differingPixels(const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
    int n = 0;
    area = area.getIntersection(a.getBounds());
    for (int y = area.getY(); y < area.getBottom(); ++y)
        for (int x = area.getX(); x < area.getRight(); ++x)
            n += a.getPixelAt(x, y) != b.getPixelAt(x, y) ? 1 : 0;
    return n;
}

juce::Rectangle<int> ringArea(ModuleComponent& card, int jack) {
    return juce::Rectangle<int>(18, 18).withCentre(card.getPortCenter(jack, false));
}

void bend(Fixture& f, juce::AudioProcessorGraph::NodeID atten) {
    synth::ui::ModCurveEditTarget(*f.editor, atten).setOnce(synth::ModCurve::preset(synth::ModCurve::Preset::Exp));
}

// A card of `type` with one cable from its first output into a VCA's gain, or null when it has no modulation output.
struct SourceRig {
    AudioEngine engine;
    AppUndoManager undo;
    std::unique_ptr<GraphEditor> editor;
    ModuleComponent* card = nullptr;
    juce::AudioProcessorGraph::NodeID atten;

    explicit SourceRig(const juce::String& type) {
        engine.initialise();
        engine.getGraph().clear();
        editor = std::make_unique<GraphEditor>(engine, &undo);
        undo.setGraphEditor(editor.get());
        auto made = synth::AIStateMapper::createModule(type);
        if (made == nullptr)
            return;
        auto src = engine.getGraph().addNode(std::move(made));
        auto vca = engine.getGraph().addNode(std::make_unique<VCAModule>());
        auto* base = dynamic_cast<ModuleBase*>(src->getProcessor());
        // A docked macro-port widget is not a module with curves of its own.
        if (base == nullptr || base->getVisibleOutputPortCount() < 1 || (type.startsWith("Macro ") && type != "Macros"))
            return;
        int gain = -1;
        for (const auto& t : dynamic_cast<ModuleBase*>(vca->getProcessor())->getModulationTargets())
            if (t.paramId == "gain")
                gain = t.channelIndex;
        atten = engine.addModRouting(src->nodeID, 0, vca->nodeID, gain);
        if (atten.uid == 0)
            return;
        editor->updateComponents();
        sizeModuleComponents(*editor);
        editor->timerCallback();
        card = findModuleComp(*editor, src->getProcessor());
    }
    ~SourceRig() {
        editor.reset();
        engine.shutdown();
    }
};

} // namespace

// Guard for the bug kind "idle mark drawn": a ring is a function of the curves, never of the card being there.
TEST(ShapedOutputRingTests, EveryOutputDrawsNoRingWhileAllItsCurvesAreStraight) {
    int swept = 0;
    for (const auto& type : synth::AIStateMapper::moduleFactoryTypeNames()) {
        SourceRig rig(type);
        if (rig.card == nullptr)
            continue;
        ++swept;
        auto& ring = rig.card->getShapedRing();
        const auto straight = paintCard(*rig.card);
        EXPECT_FALSE(ring.drawsAnything()) << type << ": a straight cable draws a ring";
        EXPECT_EQ(ring.alphaFor(0), 0.0f) << type;
        EXPECT_EQ(differingPixels(straight, paintCard(*rig.card), straight.getBounds()), 0) << type;

        synth::ui::ModCurveEditTarget(*rig.editor, rig.atten)
            .setOnce(synth::ModCurve::preset(synth::ModCurve::Preset::Exp));
        rig.editor->timerCallback();
        synth::ui::FadeAmount::stepAllForTest(1.0f);
        EXPECT_EQ(ring.stateFor(0).cables, 1) << type;
        EXPECT_FLOAT_EQ(ring.alphaFor(0), 1.0f) << type;
        EXPECT_GT(differingPixels(straight, paintCard(*rig.card), ringArea(*rig.card, 0)), 0)
            << type << ": a bent cable shows no ring";

        rig.editor->showShapedOutputs = false;
        rig.editor->timerCallback();
        synth::ui::FadeAmount::stepAllForTest(1.0f);
        EXPECT_EQ(ring.alphaFor(0), 0.0f) << type << ": the preference off still shows a ring";
        EXPECT_EQ(differingPixels(straight, paintCard(*rig.card), straight.getBounds()), 0) << type;

        rig.editor->showShapedOutputs = true;
        synth::ui::ModCurveEditTarget(*rig.editor, rig.atten).setOnce(synth::ModCurve::linear());
        rig.editor->timerCallback();
        synth::ui::FadeAmount::stepAllForTest(1.0f);
        EXPECT_FALSE(ring.drawsAnything()) << type << ": a straightened curve keeps its ring";
    }
    EXPECT_GE(swept, 5) << "the sweep found almost no module with a modulation output";
}

TEST(ShapedOutputRingTests, AMacrosKnobsOwnBentCurveRingsItsOutputAndNoOther) {
    SourceRig rig("Macros");
    ASSERT_NE(rig.card, nullptr);
    auto* macros = dynamic_cast<MacroControlModule*>(rig.card->getModule());
    ASSERT_NE(macros, nullptr);
    auto& ring = rig.card->getShapedRing();
    // The rig's own cable is straight: only the knob's curve is bent.
    const auto before = paintCard(*rig.card);
    macros->setMacroCurve(2, synth::ModCurve::preset(synth::ModCurve::Preset::Exp));
    rig.editor->timerCallback();
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_TRUE(ring.stateFor(2).knobBent);
    EXPECT_EQ(ring.stateFor(2).cables, 0);
    EXPECT_FALSE(ring.stateFor(1).knobBent);
    EXPECT_GT(differingPixels(before, paintCard(*rig.card), ringArea(*rig.card, 2)), 0);
    EXPECT_EQ(differingPixels(before, paintCard(*rig.card), ringArea(*rig.card, 1)), 0);
    rig.editor->showShapedOutputs = false;
    rig.editor->timerCallback();
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_EQ(differingPixels(before, paintCard(*rig.card), before.getBounds()), 0);
}

TEST(ShapedOutputRingTests, TheHoverTextCountsCablesAndNamesAKnobOnlyCurve) {
    using synth::ui::ShapedOutput;
    using synth::ui::ShapedOutputRing;
    EXPECT_EQ(ShapedOutputRing::tooltipText({1, false}), "1 shaped cable");
    EXPECT_EQ(ShapedOutputRing::tooltipText({3, false}), "3 shaped cables");
    EXPECT_EQ(ShapedOutputRing::tooltipText({2, true}), "2 shaped cables");
    EXPECT_EQ(ShapedOutputRing::tooltipText({0, true}), "Curve on all cables");
    EXPECT_TRUE(ShapedOutputRing::tooltipText({}).isEmpty());

    // Cables, not channels: one output feeding two bent cables says 2.
    Fixture f;
    auto vca2 = f.engine.getGraph().addNode(std::make_unique<VCAModule>());
    int gain = -1;
    for (const auto& t : dynamic_cast<ModuleBase*>(vca2->getProcessor())->getModulationTargets())
        if (t.paramId == "gain")
            gain = t.channelIndex;
    const auto second = f.engine.addModRouting(f.lfoId, 0, vca2->nodeID, gain);
    f.refresh();
    bend(f, f.attenId);
    bend(f, second);
    f.refresh();
    auto* lfo = findModuleComp(*f.editor, f.engine.getGraph().getNodeForId(f.lfoId)->getProcessor());
    ASSERT_NE(lfo, nullptr);
    EXPECT_EQ(lfo->getShapedRing().stateFor(0).cables, 2);
    EXPECT_EQ(lfo->getShapedRing().tooltipFor(0), "2 shaped cables");
}

TEST(ShapedOutputRingTests, TheRingFadesOverFramesAndJumpsUnderAnimationsOff) {
    FadeAnimateGuard animate(synth::ui::AnimationMode::full);
    Fixture f;
    auto* lfo = findModuleComp(*f.editor, f.engine.getGraph().getNodeForId(f.lfoId)->getProcessor());
    ASSERT_NE(lfo, nullptr);
    bend(f, f.attenId);
    f.refresh();
    EXPECT_TRUE(lfo->getShapedRing().drawsAnything());
    EXPECT_LT(lfo->getShapedRing().alphaFor(0), 0.01f) << "the first frame is the old picture, not a pop";
    synth::ui::FadeAmount::stepAllForTest(0.5f);
    const float mid = lfo->getShapedRing().alphaFor(0);
    EXPECT_GT(mid, 0.0f);
    EXPECT_LT(mid, 1.0f);
    synth::ui::FadeAmount::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(lfo->getShapedRing().alphaFor(0), 1.0f);

    synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
    synth::ui::ModCurveEditTarget(*f.editor, f.attenId).setOnce(synth::ModCurve::linear());
    f.refresh();
    EXPECT_EQ(lfo->getShapedRing().alphaFor(0), 0.0f) << "Animations Off lands at once";
}

// Geometry: the shaped ring (7.5 + 0.8) and the focus ring (10 + 0.8) stay clear of the output's name and the card
// edge.
TEST(ShapedOutputRingTests, TheRingsStayClearOfEveryOutputNameAndTheCardBorder) {
    constexpr float kFocusOuter = 10.8f;
    int checked = 0;
    for (const auto& type : synth::AIStateMapper::moduleFactoryTypeNames()) {
        SourceRig rig(type);
        if (rig.card == nullptr)
            continue;
        auto* base = dynamic_cast<ModuleBase*>(rig.card->getModule());
        for (int i = 0; i < base->getVisibleOutputPortCount(); ++i) {
            const auto centre = rig.card->getPortCenter(i, false);
            const auto name = synth::ui::outputJackLabelBounds(centre, 1.0f);
            EXPECT_LE((float)name.getRight(), (float)centre.x - kFocusOuter) << type << " output " << i;
            EXPECT_LE((float)centre.x + kFocusOuter, (float)rig.card->getWidth() - 2.0f) << type << " output " << i;
            ++checked;
        }
    }
    EXPECT_GT(checked, 10);
}

// ---- Keyboard ----

namespace {
juce::Component* focusJack(ModuleComponent& card, const juce::String& title) {
    for (auto* jack : card.getPortAccessiblesForTest())
        if (jack->getTitle().startsWith(title))
            return jack;
    return nullptr;
}
} // namespace

TEST(ShapedOutputRingTests, TabReachesAnOutputJackReturnOpensItsPanelAndEscReturnsTheKeys) {
    Fixture f;
    auto* lfo = findModuleComp(*f.editor, f.engine.getGraph().getNodeForId(f.lfoId)->getProcessor());
    ASSERT_NE(lfo, nullptr);
    std::unique_ptr<juce::Component> held;
    f.editor->getPortPanel().panelLauncher = [&held](std::unique_ptr<juce::Component> c, juce::Component&,
                                                     juce::Rectangle<int>) { held = std::move(c); };
    juce::Component* returned = nullptr;
    f.editor->getPortPanel().restoreFocusHookForTest = [&returned](juce::Component& c) { returned = &c; };

    lfo->setRecordFocusForTest(true);
    ASSERT_TRUE(lfo->enterFromKeyboard());
    auto* output = focusJack(*lfo, "CV output");
    if (output == nullptr)
        for (auto* jack : lfo->getPortAccessiblesForTest())
            if (jack->getTitle().endsWith(" output"))
                output = jack;
    ASSERT_NE(output, nullptr);
    EXPECT_TRUE(output->getWantsKeyboardFocus());
    for (int step = 0; step < 60 && lfo->getRecordedFocusForTest() != output; ++step)
        ASSERT_TRUE(lfo->keyPressed(kTab));
    ASSERT_EQ(lfo->getRecordedFocusForTest(), output) << "Tab never reached the output jack";

    EXPECT_TRUE(output->keyPressed(kReturn));
    auto* panel = dynamic_cast<synth::ui::PortConnectionsPanel*>(held.get());
    ASSERT_NE(panel, nullptr) << "Return opens the jack's panel";
    EXPECT_TRUE(panel->keyPressed(kEscape));
    EXPECT_EQ(returned, output) << "Esc puts the keys back on the jack";
}

TEST(ShapedOutputRingTests, AJackStaysClickThroughForTheMouse) {
    Fixture f;
    auto* lfo = findModuleComp(*f.editor, f.engine.getGraph().getNodeForId(f.lfoId)->getProcessor());
    ASSERT_NE(lfo, nullptr);
    for (auto* jack : lfo->getPortAccessiblesForTest()) {
        EXPECT_FALSE(interceptsClicks(*jack)) << jack->getTitle();
        EXPECT_FALSE(jack->getMouseClickGrabsKeyboardFocus()) << jack->getTitle();
    }
}

// ---- The All cables row ----

namespace {
struct MacrosPanelRig {
    Fixture f{false};
    std::unique_ptr<juce::Component> held;
    juce::AudioProcessorGraph::NodeID bank;
    MacroControlModule* macros = nullptr;
    ModuleComponent* card = nullptr;
    MacrosPanelRig() {
        auto node = f.engine.getGraph().addNode(std::make_unique<MacroControlModule>());
        bank = node->nodeID;
        macros = dynamic_cast<MacroControlModule*>(node->getProcessor());
        f.refresh();
        card = findModuleComp(*f.editor, macros);
        f.editor->getPortPanel().panelLauncher = [this](std::unique_ptr<juce::Component> c, juce::Component&,
                                                        juce::Rectangle<int>) { held = std::move(c); };
    }
    synth::ui::PortConnectionsPanel* open(juce::AudioProcessorGraph::NodeID node, ModuleComponent& c, int jack) {
        f.editor->getPortPanel().open(
            c, {juce::Rectangle<int>(10, 10).withCentre(c.getPortCenter(jack, false)), jack, false, false});
        (void)node;
        return dynamic_cast<synth::ui::PortConnectionsPanel*>(held.get());
    }
};
} // namespace

TEST(ShapedOutputRingTests, TheAllCablesRowIsOnMacrosOutputsOnlyAndEditsTheKnobCurveInOneUndoStep) {
    MacrosPanelRig m;
    ASSERT_NE(m.card, nullptr);
    auto* panel = m.open(m.bank, *m.card, 2);
    ASSERT_NE(panel, nullptr);
    ASSERT_NE(panel->allCablesRow(), nullptr);

    synth::ui::test_hooks::modCurvePopoverLauncherForTest() = [&](std::unique_ptr<synth::ui::ModCurveBox> box,
                                                                  juce::Component&) { m.held = std::move(box); };
    auto* chip = &panel->allCablesRow()->chip();
    ASSERT_NE(chip->target(), nullptr);
    EXPECT_TRUE(chip->target()->isMacroKnob());
    EXPECT_EQ(chip->target()->knobIndex(), 2);
    chip->onClick();
    auto* box = dynamic_cast<synth::ui::ModCurveBox*>(m.held.get());
    ASSERT_NE(box, nullptr);
    EXPECT_TRUE(m.macros->getMacroCurve(2).isLinear());
    box->presetChip(1).onClick(); // Exp
    EXPECT_FALSE(m.macros->getMacroCurve(2).isLinear());
    EXPECT_TRUE(m.macros->getMacroCurve(1).isLinear());
    ASSERT_TRUE(m.f.undo.undo());
    EXPECT_TRUE(m.macros->getMacroCurve(2).isLinear()) << "one undo step takes the whole gesture back";
    m.held.reset();
    synth::ui::test_hooks::modCurvePopoverLauncherForTest() = nullptr;

    // An LFO output has no such row.
    Fixture g;
    auto* lfo = findModuleComp(*g.editor, g.engine.getGraph().getNodeForId(g.lfoId)->getProcessor());
    ASSERT_NE(lfo, nullptr);
    std::unique_ptr<juce::Component> held;
    g.editor->getPortPanel().panelLauncher = [&held](std::unique_ptr<juce::Component> c, juce::Component&,
                                                     juce::Rectangle<int>) { held = std::move(c); };
    g.editor->getPortPanel().open(
        *lfo, {juce::Rectangle<int>(10, 10).withCentre(lfo->getPortCenter(0, false)), 0, false, false});
    auto* lfoPanel = dynamic_cast<synth::ui::PortConnectionsPanel*>(held.get());
    ASSERT_NE(lfoPanel, nullptr);
    EXPECT_EQ(lfoPanel->allCablesRow(), nullptr);
}
