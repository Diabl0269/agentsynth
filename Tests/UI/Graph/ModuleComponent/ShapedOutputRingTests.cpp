// Concern: the thin ring round an output jack whose curves are bent (docs/layout/cables.md#shaped-outputs): which
// outputs wear it, that it fades, what its hover says, where it sits against the card, the keyboard path to a jack and
// the "All cables" row of a Macros output. Pixel checks use the software renderer.
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "../ModDot/ModDotTestFixture.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/MacroControlModule.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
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
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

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
    juce::AudioProcessorGraph::NodeID srcId;
    int gainChannel = -1;

    // A further cable from output 0 into a new VCA's gain; its attenuverter, or uid 0 when it was refused.
    juce::AudioProcessorGraph::NodeID addCable() {
        auto vca = engine.getGraph().addNode(std::make_unique<VCAModule>());
        return engine.addModRouting(srcId, 0, vca->nodeID, gainChannel);
    }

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
        srcId = src->nodeID;
        gainChannel = gain;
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

// ---- The four modulator kinds: hover text, a real click, centring, the focused ring ----

namespace {
const char* const kModulatorKinds[] = {"Macros", "LFO", "ADSR", "Envelope Follower"};

void bendCable(SourceRig& rig, juce::AudioProcessorGraph::NodeID atten) {
    synth::ui::ModCurveEditTarget(*rig.editor, atten).setOnce(synth::ModCurve::preset(synth::ModCurve::Preset::Exp));
}

void settle(SourceRig& rig) {
    rig.editor->timerCallback();
    synth::ui::FadeAmount::stepAllForTest(1.0f);
}

// A press and release on the card at `at`, as the mouse delivers them.
void clickCardAt(ModuleComponent& card, juce::Point<int> at) {
    card.mouseDown(makeModuleClickWithMods(card, at, plainLeftClick()));
    card.mouseUp(makeModuleClickWithMods(card, at, plainLeftClick()));
}
} // namespace

// Cables, not channels, on every modulator kind: one bent cable reads "1 shaped cable", two read "2 shaped cables".
TEST(ShapedOutputRingTests, EveryModulatorKindsHoverTextCountsItsBentCablesNotItsChannels) {
    for (const char* type : kModulatorKinds) {
        SCOPED_TRACE(type);
        SourceRig rig(type);
        ASSERT_NE(rig.card, nullptr);
        auto& ring = rig.card->getShapedRing();
        EXPECT_TRUE(ring.tooltipFor(0).isEmpty()) << "a straight cable has no hover text";
        bendCable(rig, rig.atten);
        settle(rig);
        EXPECT_EQ(ring.tooltipFor(0), "1 shaped cable");
        const auto second = rig.addCable();
        ASSERT_NE(second.uid, 0u);
        rig.editor->updateComponents();
        bendCable(rig, second);
        settle(rig);
        EXPECT_EQ(ring.tooltipFor(0), "2 shaped cables");
        EXPECT_TRUE(ring.tooltipFor(1).isEmpty()) << "another output of the card has no ring text";
    }
}

// A press and release on the dot itself (not Tab and Return) opens the jack panel, on every output of each kind, and no
// child sits over the dot to take the press.
TEST(ShapedOutputRingTests, AMouseClickOnAnyOutputDotOpensItsPanelOnEveryModulatorKind) {
    for (const char* type : kModulatorKinds) {
        SCOPED_TRACE(type);
        SourceRig rig(type);
        ASSERT_NE(rig.card, nullptr);
        rig.editor->setDoubleClickPortDisconnectEnabled(false); // no wait for a second click
        std::unique_ptr<juce::Component> held;
        rig.editor->getPortPanel().panelLauncher = [&held](std::unique_ptr<juce::Component> c, juce::Component&,
                                                           juce::Rectangle<int>) { held = std::move(c); };
        auto* base = dynamic_cast<ModuleBase*>(rig.card->getModule());
        ASSERT_NE(base, nullptr);
        const int outputs = base->getVisibleOutputPortCount();
        EXPECT_GE(outputs, juce::String(type) == "Macros" ? 2 : 1);
        for (int i = 0; i < outputs; ++i) {
            held.reset();
            const auto dot = rig.card->getPortCenter(i, false);
            EXPECT_EQ(rig.card->getComponentAt(dot), rig.card) << "output " << i << ": a child covers the dot";
            clickCardAt(*rig.card, dot);
            auto* panel = dynamic_cast<synth::ui::PortConnectionsPanel*>(held.get());
            EXPECT_NE(panel, nullptr) << "output " << i << ": the click opened no panel";
            rig.editor->getPortPanel().close();
        }
    }
}

// ---- Centring ----

namespace {
// Where the ring sits in a card painted at `scale`, in device pixels: the centroid of what turning the ring on adds.
juce::Point<double> ringCentroid(SourceRig& rig, float scale) {
    const auto paint = [&](bool shown) {
        rig.editor->showShapedOutputs = shown;
        settle(rig);
        const int w = (int)std::ceil((float)rig.card->getWidth() * scale);
        const int h = (int)std::ceil((float)rig.card->getHeight() * scale);
        juce::Image image(juce::Image::ARGB, w, h, true, juce::SoftwareImageType());
        juce::Graphics g(image);
        g.addTransform(juce::AffineTransform::scale(scale));
        rig.card->paintEntireComponent(g, false);
        return image;
    };
    const auto with = paint(true);
    const auto without = paint(false);
    double sum = 0.0, sx = 0.0, sy = 0.0;
    for (int y = 0; y < with.getHeight(); ++y)
        for (int x = 0; x < with.getWidth(); ++x) {
            const auto a = with.getPixelAt(x, y);
            const auto b = without.getPixelAt(x, y);
            const double w = std::abs(a.getRed() - b.getRed()) + std::abs(a.getGreen() - b.getGreen()) +
                             std::abs(a.getBlue() - b.getBlue());
            sum += w;
            sx += w * (x + 0.5);
            sy += w * (y + 0.5);
        }
    return sum > 0.0 ? juce::Point<double>(sx / sum, sy / sum) : juce::Point<double>(-1.0, -1.0);
}
} // namespace

// The ring is centred on the drawn dot (the dot is filled at the port centre, 10 px across) within half a device pixel,
// at every canvas zoom, in a dark and a light theme.
TEST(ShapedOutputRingTests, TheRingIsCentredOnTheDotAtEveryZoomInDarkAndLightThemes) {
    int checked = 0;
    for (const auto& theme : synth::test::theme_sweep::sweepThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel look;
        look.applyTheme(theme);
        for (const float scale : {1.0f, 0.5f, 0.75f}) {
            SCOPED_TRACE(scale);
            SourceRig rig("LFO");
            ASSERT_NE(rig.card, nullptr);
            rig.editor->setLookAndFeel(&look);
            bendCable(rig, rig.atten);
            const auto dot = rig.card->getPortCenter(0, false);
            const auto centre = ringCentroid(rig, scale);
            ASSERT_GT(centre.x, 0.0) << "the ring painted nothing";
            EXPECT_NEAR(centre.x, dot.x * scale, 0.5);
            EXPECT_NEAR(centre.y, dot.y * scale, 0.5);
            EXPECT_EQ(dot.x, synth::ui::jackCentreX(rig.card->getWidth(), false));
            rig.editor->setLookAndFeel(nullptr);
            ++checked;
        }
    }
    EXPECT_GE(checked, 6);
}

// ---- The focused jack ----

// The keyboard focus ring (radius 10 centre line, 10.8 out) round an output dot stays clear of the card's border
// stroke on every theme, selected (the widest rim, 1.5) or not, and of the output's name.
TEST(ShapedOutputRingTests, TheFocusedJackRingStaysClearOfTheCardBorderOnEveryTheme) {
    constexpr float kFocusOuter = 10.8f;
    for (const auto& theme : synth::test::theme_sweep::sweepThemes()) {
        SCOPED_TRACE(theme.name.toStdString());
        synth::theme::AppLookAndFeel look;
        look.applyTheme(theme);
        for (const bool selected : {false, true}) {
            SourceRig rig("LFO");
            ASSERT_NE(rig.card, nullptr);
            rig.editor->setLookAndFeel(&look);
            bendCable(rig, rig.atten);
            settle(rig);
            if (selected)
                rig.editor->selectModule(rig.srcId, false);
            const auto dot = rig.card->getPortCenter(0, false);
            const auto area = juce::Rectangle<int>(dot.x - 14, dot.y - 14, rig.card->getWidth() - dot.x + 14, 28);
            const auto paint = [&] {
                juce::Image image(juce::Image::ARGB, rig.card->getWidth(), rig.card->getHeight(), true,
                                  juce::SoftwareImageType());
                juce::Graphics g(image);
                rig.card->paintEntireComponent(g, false);
                return image;
            };
            const auto plain = paint();
            synth::ui::setFocusRingsShownForTest(true);
            const auto focused = paint();
            synth::ui::setFocusRingsShownForTest(false);
            int maxX = -1;
            for (int y = area.getY(); y < area.getBottom(); ++y)
                for (int x = area.getX(); x < area.getRight(); ++x)
                    if (plain.getPixelAt(x, y) != focused.getPixelAt(x, y))
                        maxX = std::max(maxX, x);
            ASSERT_GE(maxX, 0) << "the focus ring painted nothing round the dot";
            // The border stroke is centred kCardBodyInset in; selected it is 1.5 wide, else the theme's.
            const float stroke = selected ? 1.5f : theme.metrics.borderWidth;
            const float borderInner = (float)rig.card->getWidth() - 2.0f - stroke * 0.5f;
            const float ringOuter = (float)dot.x + kFocusOuter;
            EXPECT_LT(ringOuter, borderInner) << "the focus ring reaches the border stroke";
            EXPECT_LT((float)maxX + 1.0f, borderInner + 0.01f) << "a ring pixel sits on the border stroke";
            rig.editor->setLookAndFeel(nullptr);
        }
    }
}

// ---- Macros knob captions beside the wider jack gutter ----

// A long name on a two-way (bipolar) Macros knob keeps the caption slot it had beside the 68 px gutter, and the shaped
// ring and the focus ring of its output stay clear of the output's own name.
TEST(ShapedOutputRingTests, ALongBipolarMacrosKnobNameStillFitsItsCaptionBesideTheWiderGutter) {
    Fixture f(false);
    auto node = f.engine.getGraph().addNode(std::make_unique<MacroControlModule>());
    auto* macros = dynamic_cast<MacroControlModule*>(node->getProcessor());
    ASSERT_NE(macros, nullptr);
    macros->setMacroName(1, "Grit Amount");
    dynamic_cast<juce::AudioParameterBool*>(findParameterByID(macros, MacroControlModule::bipolarParamId(1)))
        ->setValueNotifyingHost(1.0f);
    ASSERT_TRUE(macros->isBipolar(1));
    f.refresh();
    auto* card = findModuleComp(*f.editor, macros);
    ASSERT_NE(card, nullptr);
    const auto& plan = card->getCardBody()->getPlan();
    const int index = plan.findParam("macro2");
    ASSERT_GE(index, 0);
    auto* label = dynamic_cast<juce::Label*>(plan.items[(size_t)index].label);
    ASSERT_NE(label, nullptr);
    juce::GlyphArrangement glyphs;
    glyphs.addLineOfText(label->getFont(), label->getText(), 0.0f, 0.0f);
    const float needed = glyphs.getBoundingBox(0, -1, true).getWidth();
    EXPECT_EQ(label->getText(), "Grit Amount");
    // "Grit Amount" needs about 76 px and a Grid-preset slot is 47 (49 with the old 60 px gutter): the long name elides
    // either way, so the guard is that the wider gutter costs a slot no more than its 2 px share (8 px over 4 columns).
    EXPECT_GT(needed, (float)label->getWidth()) << "the name fits whole: update this guard";
    EXPECT_GE(label->getWidth(), 47 - 0) << "the caption slot shrank below its measured width beside the 68 px gutter";
    EXPECT_LE(label->getRight(), card->getWidth() - synth::cardbody::kMacroJackGutter)
        << "the caption reaches into the jack gutter";
    for (int i = 0; i < macros->getVisibleOutputPortCount(); ++i) {
        const auto centre = card->getPortCenter(i, false);
        EXPECT_LE((float)synth::ui::outputJackLabelBounds(centre, 1.0f).getRight(), (float)centre.x - 10.8f);
    }
}

// The ring is the only cue for a bent curve, on every modulator kind and on a Macros knob's own curve: no card grows or
// moves a part to make room for it, and nothing is drawn beside a Macros knob's value.
TEST(ShapedOutputRingTests, BendingACurveNeverChangesAnyModulatorCardsSizeOrItsKnobBounds) {
    for (const char* type : kModulatorKinds) {
        SCOPED_TRACE(type);
        SourceRig rig(type);
        ASSERT_NE(rig.card, nullptr);
        const auto sizeBefore = rig.card->getBounds();
        const auto jackBefore = rig.card->getPortCenter(0, false);
        std::vector<juce::Rectangle<int>> partsBefore;
        for (auto* child : rig.card->getChildren())
            partsBefore.push_back(child->getBounds());

        bendCable(rig, rig.atten);
        if (auto* macros = dynamic_cast<MacroControlModule*>(rig.card->getModule()))
            for (int i = 0; i < macros->getVisibleOutputPortCount(); ++i)
                macros->setMacroCurve(i, synth::ModCurve::preset(synth::ModCurve::Preset::Exp));
        settle(rig);
        sizeModuleComponents(*rig.editor);

        EXPECT_EQ(rig.card->getBounds(), sizeBefore) << "a bent curve resized the card";
        EXPECT_EQ(rig.card->getPortCenter(0, false), jackBefore);
        ASSERT_EQ(rig.card->getChildren().size(), (int)partsBefore.size()) << "a bent curve added a part to the card";
        for (int i = 0; i < (int)partsBefore.size(); ++i)
            EXPECT_EQ(rig.card->getChildren()[i]->getBounds(), partsBefore[(size_t)i]) << "part " << i << " moved";
    }
}
