// CardPopOutRoutesTests.cpp -- guard for the sibling-gap bug kind: a card that has a button opening a larger editor
// opens the same thing from a double-click on its own background and from the "cardOpenEditor" key. The first tests
// drive all three routes on every such card (the LFO and Filter shapes
// window cases sit in ModuleComponentMorphShapesCardTests.cpp); the sweep at the end finds a card button that opens
// something but was never given the other two routes.

#include "../../../StubPluginInstance.h"
#include "../../Layout/PointEditing/DoubleClickSequence.h"
#include "../../ModuleViews/EQCompare/FakeEqCompareSource.h"
#include "../CardBody/CardCanvas.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "CardPopOutRoutes.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/FX/ParametricEQModule.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/SamplerModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/ModuleComponent/SamplerChrome/SamplerMapWindow.h"
#include "UI/ModuleViews/EQWindow.h"
#include <chrono>

using cardbody_test::CardCanvas;
using cardbody_test::mouseAt;
using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {

// Every window a card can open, replaced by a record of what was asked for, so the test runs with no display.
struct OpenedLog {
    juce::StringArray opened;
    std::unique_ptr<EQWindow> eq;
    std::unique_ptr<synth::ui::SamplerMapView> map;

    OpenedLog() {
        synth::ui::test_hooks::eqWindowHookForTest() = [this](std::unique_ptr<EQWindow> w) {
            eq = std::move(w);
            opened.add("eq");
        };
        synth::ui::test_hooks::samplerMapWindowHookForTest() = [this](std::unique_ptr<synth::ui::SamplerMapView> v) {
            map = std::move(v);
            opened.add("map");
        };
    }
    ~OpenedLog() {
        synth::ui::test_hooks::eqWindowHookForTest() = nullptr;
        synth::ui::test_hooks::samplerMapWindowHookForTest() = nullptr;
    }
    // The editors hold references into the graph, so they go before the canvas does.
    void closeAll() {
        eq.reset();
        map.reset();
    }
};

void setChoice(juce::AudioProcessor& processor, const char* paramId, int index) {
    auto* choice = dynamic_cast<juce::AudioParameterChoice*>(findParameterByID(&processor, paramId));
    ASSERT_NE(choice, nullptr) << paramId;
    *choice = index;
}

void expectThreeRoutes(CardCanvas& canvas, NodeID id, OpenedLog& log, const juce::String& window) {
    card_routes_test::expectThreeRoutes(canvas, id, log.opened, [&log] { log.closeAll(); }, window);
}

} // namespace

TEST(CardPopOutRoutes, ParametricEQ) {
    CardCanvas canvas;
    const auto id = canvas.add(std::make_unique<ParametricEQModule>(), 0, 0);
    canvas.editor.updateComponents();
    OpenedLog log;
    expectThreeRoutes(canvas, id, log, "eq");
}

// Every way to open the window goes through one place, so one is enough here: the app's project comes with it.
TEST(CardPopOutRoutes, ParametricEQWindowGetsCompareFromTheApp) {
    CardCanvas canvas;
    const auto id = canvas.add(std::make_unique<ParametricEQModule>(), 0, 0);
    canvas.editor.updateComponents();
    canvas.editor.getCardKeyboard().setEqCompareSource(std::make_unique<synth::test::FakeEqCompareSource>());
    OpenedLog log;
    canvas.editor.selectModule(id, false);
    ASSERT_TRUE(canvas.editor.getCardKeyboard().keyPressed(juce::KeyPress('e')));
    ASSERT_NE(log.eq, nullptr);
    EXPECT_NE(log.eq->getCompare(), nullptr);
    log.closeAll();
}

// Gesture double-claim guard: the EQ card has three kinds of double-click. The curve's plot adds a band (a dot
// removes it) and opens no window; its margin and the card's empty background open the window; the card's own
// background spots the curve does not cover (beside the knobs) open it too.
TEST(CardPopOutRoutes, ParametricEQDoubleClicksByPlace) {
    CardCanvas canvas;
    auto eqOwned = std::make_unique<ParametricEQModule>();
    auto* eq = eqOwned.get();
    const auto id = canvas.add(std::move(eqOwned), 0, 0);
    canvas.editor.updateComponents();
    OpenedLog log;
    auto* card = canvas.card(id);
    ASSERT_NE(card, nullptr);
    EQCurveComponent* curve = nullptr;
    for (auto* child : card->getChildren())
        if (curve == nullptr)
            curve = dynamic_cast<EQCurveComponent*>(child);
    ASSERT_NE(curve, nullptr);
    const auto onCurve = [&](juce::Point<float> local) { synth::ui::test::sendDoubleClick(*curve, local); };

    // The plot's interior adds a band and opens nothing.
    const int bandsBefore = eq->getEnabledBandCount();
    onCurve(curve->getLocalBounds().toFloat().getCentre());
    EXPECT_EQ(eq->getEnabledBandCount(), bandsBefore + 1) << "a double-click on the curve adds a band";
    EXPECT_TRUE(log.opened.isEmpty()) << "the curve's own double-click opens no window";

    // The margin around the plotted area opens the window and adds no band.
    const int bandsNow = eq->getEnabledBandCount();
    ASSERT_FALSE(curve->plotArea().contains(juce::Point<float>(0.5f, 0.5f)));
    onCurve({0.5f, 0.5f});
    EXPECT_EQ(log.opened, juce::StringArray{"eq"}) << "the margin around the curve is the card's background";
    EXPECT_EQ(eq->getEnabledBandCount(), bandsNow) << "and adds no band";
    log.closeAll();
    log.opened.clear();

    // An empty spot of the card itself, below the curve (beside the knobs).
    const auto spot = card_routes_test::emptyBackgroundNear(*card, {card->getWidth() - 3, card->getHeight() / 2});
    ASSERT_TRUE(spot.has_value()) << "the card has some empty background";
    card->mouseDoubleClick(mouseAt(*card, spot->toFloat(), juce::ModifierKeys(), 2));
    EXPECT_EQ(log.opened, juce::StringArray{"eq"});
    log.closeAll();
    log.opened.clear();

    // The header (rename) opens nothing.
    card->mouseDoubleClick(mouseAt(*card, {20.0f, 5.0f}, juce::ModifierKeys(), 2));
    EXPECT_TRUE(log.opened.isEmpty());
}

TEST(CardPopOutRoutes, SamplerInInstrumentModeOnly) {
    CardCanvas canvas;
    const auto id = canvas.add(std::make_unique<SamplerModule>(), 0, 0);
    canvas.editor.updateComponents();
    EXPECT_EQ(canvas.card(id)->cardEditorButton(), nullptr) << "Sample mode has no editor window";
    canvas.editor.selectModule(id, false);
    EXPECT_FALSE(canvas.editor.getCardKeyboard().keyPressed(juce::KeyPress('e')));

    setChoice(*canvas.processor(id), "playMode", SamplerModule::kModeInstrument);
    canvas.editor.updateComponents();
    OpenedLog log;
    expectThreeRoutes(canvas, id, log, "map");
}

TEST(CardPopOutRoutes, DrumKitWithATrackOpensItsDrumMachine) {
    CardCanvas canvas;
    OpenedLog log;
    canvas.editor.drumKit.hasTrack = [](NodeID) { return true; };
    canvas.editor.drumKit.openDrumMachine = [&log](NodeID) { log.opened.add("drums"); };
    const auto id = canvas.add(std::make_unique<DrumKitModule>(), 0, 0);
    canvas.editor.updateComponents();
    expectThreeRoutes(canvas, id, log, "drums");
}

TEST(CardPopOutRoutes, HostedPlugin) {
    synth::test::StubBackend backend;
    backend.setFactory([] {
        return std::make_unique<synth::test::StubPluginInstance>(2, 2, "Stub", 0xC0DE09, "VST3",
                                                                 std::vector<synth::test::StubParamSpec>{});
    });
    juce::PluginDescription description;
    description.name = "Stub";
    description.pluginFormatName = "VST3";
    description.uniqueId = description.deprecatedUid = 0xC0DE09;
    description.fileOrIdentifier = "/nonexistent/test/path/Stub.vst3";

    CardCanvas canvas;
    OpenedLog log;
    canvas.editor.onOpenPluginEditorRequested = [&log](NodeID) { log.opened.add("plugin"); };
    auto owned = std::make_unique<synth::HostedPluginModule>();
    auto* hosted = owned.get();
    const auto id = canvas.add(std::move(owned), 0, 0);
    hosted->loadPlugin(description, backend);
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(2);
    while (!hosted->hasInstance() && std::chrono::steady_clock::now() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    ASSERT_TRUE(hosted->hasInstance());
    canvas.editor.updateComponents();
    expectThreeRoutes(canvas, id, log, "plugin");
}

TEST(CardPopOutRoutes, TheKeyFollowsARebindAndTheButtonTooltipNamesIt) {
    ShortcutManager shortcuts;
    CardCanvas canvas;
    canvas.editor.getCardKeyboard().setShortcutManager(&shortcuts);
    const auto id = canvas.add(std::make_unique<ParametricEQModule>(), 0, 0);
    canvas.editor.updateComponents();
    auto* button = dynamic_cast<juce::TooltipClient*>(canvas.card(id)->cardEditorButton());
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->getTooltip().contains("double-click the card")) << button->getTooltip();
    EXPECT_TRUE(button->getTooltip().endsWith("(E)")) << button->getTooltip();
    EXPECT_LE(button->getTooltip().length(), 90);

    shortcuts.setBinding("cardOpenEditor", juce::KeyPress('q'));
    EXPECT_TRUE(button->getTooltip().endsWith("(Q)")) << button->getTooltip();
    OpenedLog log;
    canvas.editor.selectModule(id, false);
    EXPECT_FALSE(canvas.editor.getCardKeyboard().keyPressed(juce::KeyPress('e')));
    EXPECT_TRUE(canvas.editor.getCardKeyboard().keyPressed(juce::KeyPress('q')));
    EXPECT_EQ(log.opened, juce::StringArray{"eq"});
    canvas.editor.getCardKeyboard().setShortcutManager(nullptr);
}

TEST(CardPopOutRoutes, TheKeyStaysOnTheCanvasAndNeverStealsATypedLetter) {
    CardCanvas canvas;
    const auto id = canvas.add(std::make_unique<ParametricEQModule>(), 0, 0);
    canvas.editor.updateComponents();
    canvas.editor.selectModule(id, false);
    auto& keys = canvas.editor.getCardKeyboard();
    juce::Component elsewhere; // a mixer column, say
    juce::TextEditor typing;
    canvas.card(id)->addAndMakeVisible(typing);
    EXPECT_TRUE(keys.canOpenCardEditor(nullptr));
    EXPECT_TRUE(keys.canOpenCardEditor(&canvas.editor));
    EXPECT_TRUE(keys.canOpenCardEditor(canvas.card(id)->cardEditorButton()));
    EXPECT_FALSE(keys.canOpenCardEditor(&elsewhere));
    EXPECT_FALSE(keys.canOpenCardEditor(&typing));
    canvas.card(id)->removeChildComponent(&typing);
}

// The sweep: any card button that reads as "open or edit something larger" must be the card's editor button. A new
// card with such a button fails here until ModuleComponent::cardEditorButton() answers it, or it is listed below.
TEST(CardPopOutRoutes, EveryCardButtonThatOpensAnEditorHasTheOtherRoutes) {
    const std::map<juce::String, const char*> exceptions{
        {"Edit Layout...", "edits the card's own layout in place; no editor window"},
    };
    juce::StringArray types{"Parametric EQ", "Sampler", "LFO", "Filter", "Drum Kit", "Hosted Plugin"};
    for (const auto& type : synth::AIStateMapper::moduleFactoryTypeNames())
        types.addIfNotAlreadyThere(type);
    int editorButtons = 0;
    for (const auto& type : types) {
        auto processor = synth::AIStateMapper::createModule(type);
        if (processor == nullptr)
            continue;
        if (type == "Sampler")
            setChoice(*processor, "playMode", SamplerModule::kModeInstrument);
        if (type == "LFO")
            setChoice(*processor, "shape", LFOModule::kCustomShapeIndex);
        if (type == "Filter")
            setChoice(*processor, "filterType", FilterModule::kCustomTypeIndex);
        CardCanvas canvas;
        canvas.editor.drumKit.hasTrack = [](NodeID) { return true; };
        const auto id = canvas.add(std::move(processor), 0, 0);
        canvas.editor.updateComponents();
        auto* card = canvas.card(id);
        if (card == nullptr)
            continue;
        card->timerCallback();
        editorButtons += card->cardEditorButton() != nullptr ? 1 : 0;
        for (auto* child : card->getChildren()) {
            auto* button = dynamic_cast<juce::Button*>(child);
            if (button == nullptr || !button->isVisible() || !button->isEnabled())
                continue;
            const auto name = button->getTitle().isNotEmpty() ? button->getTitle() : button->getButtonText();
            const bool opensEditor = name.startsWith("Open ") || name.startsWith("Edit ") || name == "Drum machine";
            if (opensEditor && button != card->cardEditorButton())
                EXPECT_TRUE(exceptions.count(name) != 0)
                    << type << ": \"" << name << "\" opens something but a double-click on the card and the key do not";
        }
    }
    EXPECT_GE(editorButtons, 5) << "the sweep no longer sees the editor buttons";
}
