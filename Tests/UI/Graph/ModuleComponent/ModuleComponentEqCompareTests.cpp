// Compare on the Parametric EQ card (docs/layout/visualizers.md#compare-on-the-card): the button and the names above
// the curve, what is listened to and when, the ticks outliving the card, and the copy the All EQs window takes on
// opening.

#include "../../../TestWait.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../ModuleViews/EQCompare/FakeEqCompareSource.h"
#include "../CardBody/CardCanvas.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/ModuleComponent/ModuleComponentEQCompare.h"
#include "UI/Layout/PopupHost.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/AllEqs/EqEditLineParts.h"
#include "UI/ModuleViews/EQCompare/EQCardTicks.h"
#include "UI/ModuleViews/EQCompare/EQCompareLayer.h"
#include <gtest/gtest.h>

using cardbody_test::CardCanvas;
using synth::test::FakeEqCompareSource;
using synth::ui::AllEqsHost;
using synth::ui::EQCardCompare;
using synth::ui::EQComparedNames;
using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {

const char* const kLong = "Extraordinarily long vocal double with harmonies";

class EqCardCompare : public ::testing::Test {
protected:
    EqCardCompare() {
        AllEqsHost::setCreatesNativeWindowsForTest(false);
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> content,
                                                                 juce::Rectangle<int> area) {
            box.reset();
            list = std::move(content);
            box = std::make_unique<juce::CallOutBox>(*list, area, &canvas->editor);
            return box.get();
        };
    }
    ~EqCardCompare() override {
        box.reset();
        list.reset();
        synth::ui::test_hooks::popoverLauncherForTest() = {};
        canvas.reset();
        AllEqsHost::setCreatesNativeWindowsForTest(true);
    }

    /** A project of five channels, then an EQ card with a band. */
    void withProject() {
        auto made = std::make_unique<FakeEqCompareSource>();
        source = made.get();
        for (const auto* name : {"Kick", "Vocal", "Keys", "Bass", "Snare"})
            source->add(name);
        canvas->editor.getCardKeyboard().setEqCompareSource(std::move(made));
        addEq();
    }
    void addEq() {
        auto eq = synth::AIStateMapper::createModule("Parametric EQ");
        id = canvas->add(std::move(eq), 0, 0);
        canvas->editor.updateComponents();
    }

    ModuleComponent& card() { return *canvas->card(id); }
    EQCardCompare& compare() { return *card().getEqCompareForTest(); }
    juce::Button& button() { return *compare().button(); }
    juce::String uuid() { return canvas->engine.getGraph().getNodeForId(id)->properties["uuid"].toString(); }
    synth::ui::EQCardTicks& ticks() { return canvas->editor.getCardKeyboard().getEqCardTicks(); }
    AllEqsHost& host() { return canvas->editor.getCardKeyboard().getAllEqs(); }
    void press() { button().onClick(); }
    void tick(std::initializer_list<const char*> names) {
        if (compare().getModel() == nullptr)
            press();
        for (const auto* name : names)
            compare().getModel()->toggle({name});
    }
    /** Sets the open window's ticks, as its own list would. */
    void tickInWindow(synth::ui::EqTicks names) {
        host().showEq(uuid(), std::move(names));
        synth::test::flushMessageQueue();
    }
    void openWindow() {
        card().openEqWindow();
        synth::test::flushMessageQueue();
    }
    /** What a snapshot restore that cannot keep the nodes does: every module and card is made anew. */
    void rebuildGraph() {
        auto& graph = canvas->engine.getGraph();
        const auto state = synth::AIStateMapper::graphToJSON(graph);
        canvas->editor.detachAllModuleComponents();
        ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(state, graph, true, true));
        canvas->editor.updateComponents();
    }

    juce::ScopedJuceInitialiser_GUI gui;
    std::unique_ptr<juce::Component> list;
    std::unique_ptr<juce::CallOutBox> box;
    std::unique_ptr<CardCanvas> canvas = std::make_unique<CardCanvas>();
    FakeEqCompareSource* source = nullptr;
    NodeID id;
};

} // namespace

TEST_F(EqCardCompare, WithNoProjectToCompareWithThereIsNoButton) {
    addEq();
    EXPECT_EQ(compare().button(), nullptr);
    EXPECT_EQ(card().findChildWithID("eqCardCompare"), nullptr);
}

TEST_F(EqCardCompare, ACardBuiltBeforeTheProjectArrivesGetsItsButton) {
    addEq();
    canvas->editor.getCardKeyboard().setEqCompareSource(std::make_unique<FakeEqCompareSource>());
    ASSERT_NE(compare().button(), nullptr);
    EXPECT_TRUE(button().isVisible());
}

TEST_F(EqCardCompare, WithNothingTickedNothingIsAskedOrListenedTo) {
    withProject();
    EXPECT_EQ(button().getButtonText(), "Compare");
    EXPECT_EQ(button().getTitle(), "Compare with other tracks");
    EXPECT_EQ(button().getTooltip(), "Compare with other tracks");
    EXPECT_EQ(compare().getModel(), nullptr);
    EXPECT_EQ(compare().getLayer(), nullptr);
    EXPECT_EQ(source->asked, 0);
    EXPECT_EQ(source->edited.tap->listenerCount(), 0);
}

TEST_F(EqCardCompare, TheButtonCountsAndTheNamesFollowTheTicks) {
    withProject();
    tick({"Vocal"});
    EXPECT_EQ(button().getButtonText(), "Compare 1");
    tick({"Keys", "Bass", "Snare"});
    EXPECT_EQ(button().getButtonText(), "Compare 4");
    EXPECT_EQ(compare().getNames()->texts().joinIntoString("|"), "Vocal|Keys|Bass|+1");
    EXPECT_EQ(button().getDescription(), "Compared with Vocal, Keys, Bass, Snare");
    tick({"Vocal", "Keys", "Bass", "Snare"});
    EXPECT_EQ(button().getButtonText(), "Compare");
    EXPECT_TRUE(compare().getNames()->texts().isEmpty());
}

TEST_F(EqCardCompare, LongNamesAreCutToTheRoomBeforeTheIcons) {
    withProject();
    source->shown.tracks[0].name = kLong;
    source->shown.tracks[1].name = juce::String(kLong) + " two";
    tick({"Kick", "Vocal", "Keys"});
    const auto* names = compare().getNames();
    const auto* spectrum = card().findChildWithID("eqPopOut");
    ASSERT_NE(spectrum, nullptr);
    EXPECT_LT(names->getRight(), spectrum->getX());
    EXPECT_GE(names->getX(), button().getRight());
    EXPECT_TRUE(names->texts()[0].endsWith("..."));
    EXPECT_EQ(names->texts().size(), 3);
}

TEST(EqComparedNames, FewerNamesBeforeAnyIsUnreadable) {
    juce::ScopedJuceInitialiser_GUI gui;
    std::vector<EQComparedNames::Name> names;
    for (const auto* name : {"Electric guitar", "Backing vocals", "Sub bass line", "Room"})
        names.push_back({name, name, juce::Colours::red});

    const auto wide = EQComparedNames::place(names, 600);
    ASSERT_EQ(wide.size(), 4u);
    EXPECT_EQ(wide[3].text, "+1");
    EXPECT_EQ(wide[3].tip, "Room");
    EXPECT_TRUE(wide[0].tip.isEmpty());

    const auto narrow = EQComparedNames::place(names, 110);
    ASSERT_FALSE(narrow.empty());
    EXPECT_LT(narrow.size(), 4u);
    EXPECT_TRUE(narrow.back().id.isEmpty());
    EXPECT_LE(narrow.back().x + narrow.back().width, 110.0f);
}

TEST_F(EqCardCompare, TickedTracksAreHeardAndClashesAreNotNamed) {
    withProject();
    tick({"Vocal"});
    auto* layer = compare().getLayer();
    ASSERT_NE(layer, nullptr);
    EXPECT_EQ(layer->getBounds(), card().findChildWithID("eqCardCurve")->getBounds());
    for (int i = 0; i < 60; ++i) {
        source->play(1, {{"Vocal", 1010.0}});
        layer->stepForTest(33.0);
    }
    EXPECT_TRUE(compare().getModel()->isListening());
    EXPECT_GT(layer->getLook().traceAlpha("Vocal"), 0.9f);
    EXPECT_GT(layer->getLook().heatAt(1000.0f), 0.0f);
    EXPECT_TRUE(layer->getLabels().empty());
}

TEST_F(EqCardCompare, TheTicksSurviveACardBuiltAgain) {
    withProject();
    tick({"Vocal", "Keys"});
    const auto eq = uuid();
    rebuildGraph();
    id = canvas->engine.getGraph().getNodes().getLast()->nodeID;
    for (auto* node : canvas->engine.getGraph().getNodes())
        if (node->properties["uuid"].toString() == eq)
            id = node->nodeID;
    EXPECT_EQ(button().getButtonText(), "Compare 2");
    EXPECT_EQ(compare().getNames()->texts().joinIntoString("|"), "Vocal|Keys");
}

TEST_F(EqCardCompare, ADeletedEqAndAnotherProjectDropTheTicks) {
    withProject();
    tick({"Vocal"});
    const auto eq = uuid();
    EXPECT_TRUE(ticks().has(eq));
    canvas->editor.detachAllModuleComponents();
    canvas->engine.getGraph().removeNode(id);
    canvas->editor.updateComponents();
    EXPECT_FALSE(ticks().has(eq));

    addEq();
    tick({"Keys"});
    const auto second = uuid();
    canvas->editor.getCardKeyboard().closeForAnotherProject();
    EXPECT_FALSE(ticks().has(second));
}

TEST_F(EqCardCompare, TheWindowTakesACopyOfTheTicksWhenTheCardOpensIt) {
    withProject();
    tick({"Vocal", "Keys"});
    openWindow();
    EXPECT_EQ(host().getTicks(), (std::vector<juce::String>{"Vocal", "Keys"}));

    tickInWindow({"Vocal", "Keys", "Bass"});
    EXPECT_EQ(compare().getModel()->compared(), (std::vector<juce::String>{"Vocal", "Keys"}));
    compare().getModel()->toggle({"Vocal"});
    EXPECT_EQ(host().getTicks(), (std::vector<juce::String>{"Vocal", "Keys", "Bass"}));

    openWindow(); // the card's ticks replace the window's
    EXPECT_EQ(host().getTicks(), (std::vector<juce::String>{"Keys"}));
}

TEST_F(EqCardCompare, ACardWithNothingTickedLeavesAnOpenWindowsTicksAlone) {
    withProject();
    openWindow();
    tickInWindow({"Bass"});
    openWindow();
    EXPECT_EQ(host().getTicks(), (std::vector<juce::String>{"Bass"}));
}

TEST_F(EqCardCompare, TheButtonIsTheFirstKeyboardStopAndTakesReturnAndSpace) {
    withProject();
    const auto stops = card().getKeyboardControls();
    ASSERT_GE(stops.size(), 3u);
    EXPECT_EQ(stops[0], compare().button());
    EXPECT_EQ(stops[2], card().findChildWithID("eqPopOut"));
    EXPECT_TRUE(button().getWantsKeyboardFocus());
    EXPECT_FALSE(compare().getNames()->getWantsKeyboardFocus());
    EXPECT_TRUE(static_cast<juce::Component&>(button()).keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
}

TEST_F(EqCardCompare, DeletingTheEqWithTheListOpenIsClean) {
    withProject();
    press();
    EXPECT_TRUE(compare().isListOpen());
    canvas->editor.detachAllModuleComponents();
    canvas->engine.getGraph().removeNode(id);
    canvas->editor.updateComponents();
    synth::test::flushMessageQueue();
}

TEST_F(EqCardCompare, HidingTheCardClosesTheList) {
    withProject();
    press();
    ASSERT_TRUE(compare().isListOpen());
    card().setVisible(false);
    EXPECT_TRUE(synth::test::waitUntil([&] { return !compare().isListOpen(); }));
}

TEST_F(EqCardCompare, TheCardKeepsItsSize) {
    withProject();
    const auto size = card().getBounds();
    tick({"Vocal", "Keys", "Bass", "Snare"});
    EXPECT_EQ(card().getBounds(), size);
}

TEST_F(EqCardCompare, EscapeInTheListGivesTheKeysBackToTheButton) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere())
        GTEST_SKIP() << "needs native windows";
    synth::ui::test_hooks::popoverLauncherForTest() = {}; // the app's own box, whose Escape is under test
    withProject();
    canvas->editor.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    canvas->editor.setVisible(true);
    press();
    ASSERT_TRUE(compare().isListOpen());
    synth::test::flushMessageQueue();
    juce::CallOutBox* shown = nullptr;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        if (auto* found = dynamic_cast<juce::CallOutBox*>(desktop.getComponent(i)))
            shown = found;
    for (auto* child : canvas->editor.getChildren())
        if (auto* found = dynamic_cast<juce::CallOutBox*>(child))
            shown = found;
    ASSERT_NE(shown, nullptr);
    ASSERT_TRUE(static_cast<juce::Component&>(*shown).keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_TRUE(synth::test::waitUntil([&] { return button().hasKeyboardFocus(false); }));
    EXPECT_FALSE(compare().isListOpen());
}

TEST_F(EqCardCompare, ATrackRemovedWithTheListOpenIsClean) {
    withProject();
    tick({"Vocal", "Keys"});
    ASSERT_TRUE(compare().isListOpen());
    source->shown.tracks.erase(source->shown.tracks.begin() + 1); // Vocal
    source->feeds.erase("Vocal");
    source->sendSynchronousChangeMessage();
    synth::test::flushMessageQueue();
    EXPECT_EQ(button().getButtonText(), "Compare 1");
    EXPECT_EQ(compare().getNames()->texts().joinIntoString("|"), "Keys");
}

TEST_F(EqCardCompare, AnotherProjectWithTheListOpenIsClean) {
    withProject();
    tick({"Vocal"});
    const auto eq = uuid();
    canvas->editor.getCardKeyboard().closeForAnotherProject();
    canvas->editor.detachAllModuleComponents();
    canvas->engine.getGraph().clear();
    canvas->editor.updateComponents();
    synth::test::flushMessageQueue();
    EXPECT_FALSE(ticks().has(eq));
}

TEST(EqCardCompareMotion, TheCountIsCoveredByTheEdgeRatherThanDropped) {
    juce::ScopedJuceInitialiser_GUI gui;
    const auto drawn = [](const juce::String& text, int width) {
        synth::ui::EqLineButton button("compare", synth::ui::EqLineButton::Style::Filled);
        button.setCompact();
        button.setButtonText(text);
        button.setBounds(0, 0, width, 22);
        return button.createComponentSnapshot(button.getLocalBounds());
    };
    synth::ui::EqLineButton full("compare", synth::ui::EqLineButton::Style::Filled);
    full.setCompact();
    full.setButtonText("Compare 2");
    const int narrow = full.idealWidth() - 3; // on its way there: the digit does not quite fit yet

    const auto with = drawn("Compare 2", narrow), without = drawn("Compare ", narrow);
    int changed = 0;
    for (int y = 0; y < with.getHeight(); ++y)
        for (int x = 0; x < with.getWidth(); ++x)
            changed += with.getPixelAt(x, y) != without.getPixelAt(x, y) ? 1 : 0;
    EXPECT_GT(changed, 0);
}

TEST(EqCardCompareMotion, AStalledTickStillLeavesMostOfTheFadeToRun) {
    EXPECT_LT(synth::ui::EQCompareLayer::tickMs(900.0), 0.25 * 160.0);
    EXPECT_DOUBLE_EQ(synth::ui::EQCompareLayer::tickMs(16.0), 16.0);
}
