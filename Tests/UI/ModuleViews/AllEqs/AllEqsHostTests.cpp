// AllEqsHostTests.cpp -- the one All EQs window over a bare canvas (docs/layout/visualizers.md#the-all-eqs-window): it
// is switched, never doubled, survives edits that rebuild the graph, and never outlives the EQ under it. The windows
// have no native peer, so every one of these runs on a headless machine.

#include "../../../TestWait.h"
#include "../../../UniqueTempDir.h"
#include "../../Graph/CardBody/CardCanvas.h"
#include "../EQCompare/FakeEqCompareSource.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AllEqsAppRig.h"
#include "Modules/FX/ParametricEQModule.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/SearchPillField.h"
#include "UI/ModuleViews/AllEqs/AllEqsEditLine.h"
#include "UI/ModuleViews/AllEqs/AllEqsHost.h"
#include "UI/ModuleViews/AllEqs/AllEqsShell.h"
#include "UI/ModuleViews/AllEqs/AllEqsTrackList.h"
#include "UI/ModuleViews/AllEqs/AllEqsWindow.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/EQWindow.h"
#include <gtest/gtest.h>

using cardbody_test::CardCanvas;
using synth::ui::AllEqsHost;
using synth::ui::AllEqsWindow;
using synth::ui::PopupMotion;
using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {

/** A command target that records the keys it is handed, as the main window does with the ones it runs. */
struct RecordingMainWindow
    : juce::Component
    , juce::ApplicationCommandTarget {
    std::vector<juce::KeyPress> received;
    bool keyPressed(const juce::KeyPress& k) override {
        received.push_back(k);
        return true;
    }
    ApplicationCommandTarget* getNextCommandTarget() override { return nullptr; }
    void getAllCommands(juce::Array<juce::CommandID>&) override {}
    void getCommandInfo(juce::CommandID, juce::ApplicationCommandInfo&) override {}
    bool perform(const InvocationInfo&) override { return false; }
};

int openAllEqsWindows() {
    int count = 0;
    for (int i = 0; i < juce::TopLevelWindow::getNumTopLevelWindows(); ++i)
        count += dynamic_cast<AllEqsWindow*>(juce::TopLevelWindow::getTopLevelWindow(i)) != nullptr ? 1 : 0;
    return count;
}

/** Walks `press` up from `origin` as JUCE does: the dialog's key listeners before the dialog itself. */
bool dispatchKey(AllEqsWindow& window, juce::Component& origin, const juce::KeyPress& press) {
    for (auto* target = &origin; target != nullptr; target = target->getParentComponent()) {
        if (target == &window && PopupMotion::offerKeyToDialogForTest(window, press))
            return true;
        if (target->keyPressed(press))
            return true;
    }
    return false;
}

const juce::KeyPress kEscape(juce::KeyPress::escapeKey);
const juce::KeyPress kCmdW('w', juce::ModifierKeys::commandModifier, 0);

class AllEqs : public ::testing::Test {
protected:
    AllEqs() {
        AllEqsHost::setCreatesNativeWindowsForTest(false);
        a = canvas->add(eqWithBand(100.0f), 0, 0);
        b = canvas->add(eqWithBand(1000.0f), 700, 0);
        canvas->editor.updateComponents();
    }
    ~AllEqs() override {
        canvas.reset();
        AllEqsHost::setCreatesNativeWindowsForTest(true);
    }

    static std::unique_ptr<ParametricEQModule> eqWithBand(float hz) {
        auto eq = std::make_unique<ParametricEQModule>();
        eq->setBandFreq(0, hz);
        eq->setBandGain(0, 6.0f);
        eq->setBandEnabled(0, true);
        return eq;
    }

    AllEqsHost& host() { return canvas->editor.getCardKeyboard().getAllEqs(); }
    juce::AudioProcessorGraph& graph() { return canvas->engine.getGraph(); }
    juce::String uuid(NodeID id) { return graph().getNodeForId(id)->properties["uuid"].toString(); }
    ParametricEQModule& eq(NodeID id) { return *dynamic_cast<ParametricEQModule*>(canvas->processor(id)); }
    void openFromCard(NodeID id) {
        canvas->card(id)->openEqWindow();
        synth::test::flushMessageQueue();
    }
    /** What a snapshot restore that cannot keep the nodes does: every module is made anew under its old uuid. */
    void rebuildGraph() {
        const auto state = synth::AIStateMapper::graphToJSON(graph());
        canvas->editor.detachAllModuleComponents();
        ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(state, graph(), true, true));
        canvas->editor.updateComponents();
    }

    std::unique_ptr<CardCanvas> canvas = std::make_unique<CardCanvas>();
    NodeID a, b;
};

} // namespace

TEST_F(AllEqs, ASecondCardSwitchesTheOneWindow) {
    openFromCard(a);
    ASSERT_NE(host().getWindow(), nullptr);
    const juce::Component::SafePointer<AllEqsWindow> window(host().getWindow());
    EXPECT_EQ(window->getName(), "All EQs");
    EXPECT_EQ(host().getEditedEq(), uuid(a));

    openFromCard(b);
    EXPECT_EQ(host().getWindow(), window.getComponent());
    EXPECT_EQ(openAllEqsWindows(), 1);
    EXPECT_EQ(host().getEditedEq(), uuid(b));
    EXPECT_NEAR(host().getBody()->getCurve().xForFreq(eq(b).getBandSnapshots()[0].freqHz),
                host().getBody()->getCurve().xForFreq(1000.0f), 0.5f);
}

TEST_F(AllEqs, OpeningTheSameEqAgainKeepsItsBody) {
    openFromCard(a);
    auto* body = host().getBody();
    openFromCard(a);
    EXPECT_EQ(host().getBody(), body);
    EXPECT_EQ(openAllEqsWindows(), 1);
}

TEST_F(AllEqs, TheWindowBlocksNothingBehindIt) {
    openFromCard(a);
    ASSERT_NE(host().getWindow(), nullptr);
    EXPECT_EQ(juce::ModalComponentManager::getInstance()->getNumModalComponents(), 0);
    EXPECT_FALSE(canvas->editor.isCurrentlyBlockedByAnotherModalComponent());
}

// The caller can be a control of the body the switch destroys.
TEST_F(AllEqs, ASwitchWaitsUntilItsCallerHasReturnedAndTheLastOneWins) {
    openFromCard(a);
    const juce::Component::SafePointer<EQWindow> old(host().getBody());
    host().showEq(uuid(b));
    EXPECT_NE(old.getComponent(), nullptr);
    EXPECT_EQ(host().getEditedEq(), uuid(a));
    host().showEq(uuid(a)); // back before it happened
    synth::test::flushMessageQueue();
    EXPECT_EQ(host().getBody(), old.getComponent());

    host().showEq(uuid(b));
    synth::test::flushMessageQueue();
    EXPECT_EQ(old.getComponent(), nullptr) << "the old body is destroyed, not hidden";
    EXPECT_EQ(host().getEditedEq(), uuid(b));
}

TEST_F(AllEqs, ASwitchEndsTheSoloTheOldCurveStarted) {
    openFromCard(a);
    host().getBody()->getCurve().setSelectedBand(0);
    ASSERT_TRUE(host().getBody()->getCurve().toggleSoloSelectedBand());
    ASSERT_EQ(eq(a).getSoloBand(), 0);
    openFromCard(b);
    EXPECT_LT(eq(a).getSoloBand(), 0);
}

TEST_F(AllEqs, ASwitchKeepsTheSpectrumChoiceAndDropsTheSelection) {
    openFromCard(a);
    host().getBody()->getCurve().setSelectedBand(0);
    host().getWindow()->getShell().getToolbar().getSpectrumToggle().triggerClick();
    synth::test::flushMessageQueue();
    ASSERT_FALSE(host().getBody()->getCurve().getShowSpectrum());
    openFromCard(b);
    EXPECT_FALSE(host().getBody()->getCurve().getShowSpectrum());
    EXPECT_FALSE(host().getWindow()->getShell().getToolbar().getSpectrumToggle().getToggleState());
    EXPECT_TRUE(host().getBody()->getCurve().getSelectedBands().empty());
}

TEST_F(AllEqs, TheTicksOutliveABodyInTheOrderTheyWereMade) {
    auto source = std::make_unique<synth::test::FakeEqCompareSource>();
    auto* project = source.get();
    for (const auto* name : {"Kick", "Bass", "Lead"})
        project->add(name);
    canvas->editor.getCardKeyboard().setEqCompareSource(std::move(source));
    openFromCard(a);
    host().getBody()->getCompare()->getModel().toggle({"Lead"});
    host().getBody()->getCompare()->getModel().toggle({"Kick"});
    EXPECT_EQ(host().getTicks(), (synth::ui::EqTicks{"Lead", "Kick"}));

    project->shown.tracks.pop_back(); // Lead is no channel this EQ can be compared with
    openFromCard(b);
    auto& model = host().getBody()->getCompare()->getModel();
    EXPECT_EQ(model.compared(), (std::vector<juce::String>{"Kick"}));
    EXPECT_EQ(host().getTicks(), (synth::ui::EqTicks{"Lead", "Kick"})) << "hidden, not lost";

    host().showEq(uuid(b), synth::ui::EqTicks{"Bass"});
    EXPECT_EQ(model.compared(), (std::vector<juce::String>{"Bass"})) << "given ticks replace them";
    host().close();
}

TEST_F(AllEqs, ClosingTheWindowDropsTheTicks) {
    auto source = std::make_unique<synth::test::FakeEqCompareSource>();
    source->add("Kick");
    canvas->editor.getCardKeyboard().setEqCompareSource(std::move(source));
    openFromCard(a);
    host().getBody()->getCompare()->getModel().toggle({"Kick"});

    // Closed by its own key, not through the host.
    ASSERT_TRUE(dispatchKey(*host().getWindow(), host().getWindow()->getShell(), kEscape));
    synth::test::flushMessageQueue();
    openFromCard(a);
    EXPECT_TRUE(host().getTicks().empty());
    EXPECT_TRUE(host().getBody()->getCompare()->getModel().compared().empty());

    host().getBody()->getCompare()->getModel().toggle({"Kick"});
    host().close();
    host().showForChannel({});
    synth::test::flushMessageQueue();
    EXPECT_TRUE(host().getTicks().empty()) << "the mixer's way in starts clean too";
    host().close();
}

TEST_F(AllEqs, AnEditThatFreesNoEqChangesNothing) {
    openFromCard(a);
    auto* body = host().getBody();
    NodeID added;
    canvas->undo.recordStructuralChange(graph(), [&] {
        added = canvas->add(eqWithBand(300.0f), 0, 700);
        canvas->editor.updateComponents();
    });
    ASSERT_TRUE(canvas->undo.undo());
    ASSERT_EQ(graph().getNodeForId(added), nullptr);
    EXPECT_EQ(host().getBody(), body);
    canvas->editor.detachAllModuleComponents(); // which nodes go is unknown here
    EXPECT_EQ(host().getBody(), body);
    canvas->editor.updateComponents();
    EXPECT_EQ(host().getBody(), body);
    canvas->editor.requestDeleteModule(b);
    EXPECT_EQ(host().getBody(), body) << "another EQ was deleted";
}

TEST_F(AllEqs, AnEqWithANewModuleIsShownAgainAsItWas) {
    openFromCard(a);
    const auto edited = uuid(a);
    auto* oldModule = &eq(a);
    host().getBody()->getCurve().setSelectedBand(0);
    host().getBody()->getCurve().setShowSpectrum(false);
    const juce::Component::SafePointer<AllEqsWindow> window(host().getWindow());
    rebuildGraph();
    ASSERT_EQ(host().getWindow(), window.getComponent());
    EXPECT_EQ(host().getEditedEq(), edited);
    auto* node = host().getWindow()->getShell().getNode();
    EXPECT_NE(node->getProcessor(), oldModule);
    EXPECT_EQ(graph().getNodeForId(node->nodeID), node) << "the live one, not the freed one";
    EXPECT_EQ(host().getBody()->getCurve().getSelectedBand(), 0);
    EXPECT_FALSE(host().getBody()->getCurve().getShowSpectrum());
}

TEST_F(AllEqs, DeletingTheEditedEqsCardMovesToAnotherEqThenStaysEmpty) {
    openFromCard(a);
    canvas->editor.requestDeleteModule(a);
    ASSERT_NE(host().getWindow(), nullptr);
    EXPECT_EQ(host().getEditedEq(), uuid(b));
    canvas->editor.requestDeleteModule(b);
    ASSERT_NE(host().getWindow(), nullptr) << "it can still add one";
    EXPECT_EQ(host().getBody(), nullptr);
    EXPECT_TRUE(host().getEditedEq().isEmpty());
    EXPECT_TRUE(host().getWindow()->getShell().getEmptyText().contains("No tracks yet")) << "none to press Add EQ on";
    EXPECT_TRUE(dispatchKey(*host().getWindow(), host().getWindow()->getShell(), kEscape));
    synth::test::flushMessageQueue();
    EXPECT_EQ(openAllEqsWindows(), 0) << "Escape closes it empty too";
}

TEST_F(AllEqs, ATickInTheListAndInTheCompareButtonsListIsOneTick) {
    auto source = std::make_unique<synth::test::FakeEqCompareSource>();
    source->add("Kick");
    canvas->editor.getCardKeyboard().setEqCompareSource(std::move(source));
    for (const auto id : {a, b}) { // also with the body of a switch
        openFromCard(id);
        auto& model = host().getBody()->getCompare()->getModel();
        auto& box = host().getWindow()->getShell().getList().getPlayingRow().getTickBox();
        EXPECT_FALSE(box.isEnabled()) << "nothing plays with it";
        model.toggle({"Kick"});
        EXPECT_EQ(host().getTicks(), (synth::ui::EqTicks{"Kick"}));
        model.untick({"Kick"});
        EXPECT_TRUE(host().getTicks().empty());
    }
    host().close();
}

TEST_F(AllEqs, AnUndoThatRemovesTheEditedEqMovesToAnother) {
    NodeID added;
    canvas->undo.recordStructuralChange(graph(), [&] {
        added = canvas->add(eqWithBand(300.0f), 0, 700);
        canvas->editor.updateComponents();
    });
    openFromCard(added);
    ASSERT_TRUE(canvas->undo.undo());
    ASSERT_EQ(graph().getNodeForId(added), nullptr);
    ASSERT_NE(host().getWindow(), nullptr);
    EXPECT_TRUE(host().getEditedEq() == uuid(a) || host().getEditedEq() == uuid(b));
}

TEST_F(AllEqs, TheEqDeletedWhileTheWindowFadesOutIsNeverTouchedAgain) {
    openFromCard(a);
    juce::Component::SafePointer<AllEqsWindow> window(host().getWindow());
    PopupMotion::setAnimateOffScreenForTest(true);
    window->closeButtonPressed();
    const bool fading = window != nullptr && window->isVisible();
    canvas->editor.requestDeleteModule(a);
    if (window != nullptr)
        window->getShell().getBody()->getCurve().timerCallback();
    PopupMotion::setAnimateOffScreenForTest(false);
    EXPECT_TRUE(fading);
    EXPECT_EQ(host().getWindow(), nullptr) << "a closing window follows nothing";
    canvas->card(b)->openEqWindow(); // a fresh one, not the fading one
    EXPECT_EQ(window.getComponent(), nullptr);
    EXPECT_EQ(openAllEqsWindows(), 1);
}

TEST_F(AllEqs, ADragIsOneUndoStepAlsoWhenASwitchCutsIt) {
    openFromCard(a);
    auto& curve = host().getBody()->getCurve();
    curve.onGestureStart();
    eq(a).setBandGain(0, 12.0f);
    curve.onGestureEnd();
    ASSERT_TRUE(canvas->undo.undo());
    EXPECT_NEAR(eq(a).getBandSnapshots()[0].gainDb, 6.0f, 0.1f);

    curve.onGestureStart();
    eq(a).setBandGain(0, -9.0f);
    host().showEq(uuid(b));
    synth::test::flushMessageQueue();
    ASSERT_TRUE(canvas->undo.undo());
    EXPECT_NEAR(eq(a).getBandSnapshots()[0].gainDb, 6.0f, 0.1f);
}

TEST_F(AllEqs, ADragCutByADeleteRecordsNoStepOfItsOwn) {
    openFromCard(a);
    auto& curve = host().getBody()->getCurve();
    curve.onGestureStart();
    host().beforeNodesRemoved({b});
    eq(a).setBandGain(0, 12.0f);
    host().beforeNodesRemoved({a});
    curve.onGestureEnd();
    EXPECT_FALSE(canvas->undo.canUndo());
}

TEST_F(AllEqs, EscapeEndsASoloFirstThenClosesAndCmdWCloses) {
    openFromCard(a);
    auto* curve = &host().getBody()->getCurve();
    curve->setSelectedBand(0);
    ASSERT_TRUE(curve->toggleSoloSelectedBand());
    EXPECT_TRUE(dispatchKey(*host().getWindow(), *curve, kEscape));
    ASSERT_NE(host().getWindow(), nullptr) << "the first Escape is the solo's";
    EXPECT_LT(eq(a).getSoloBand(), 0);
    EXPECT_TRUE(dispatchKey(*host().getWindow(), *curve, kEscape));
    EXPECT_EQ(host().getWindow(), nullptr);

    openFromCard(a);
    ASSERT_NE(host().getWindow(), nullptr);
    EXPECT_TRUE(dispatchKey(*host().getWindow(), host().getBody()->getCurve(), kCmdW));
    EXPECT_EQ(host().getWindow(), nullptr);
}

TEST_F(AllEqs, SpaceAndUndoReachTheAppFromTheBodyTheWindowAndACanvasInItsOwnWindow) {
    const juce::KeyPress space(' ', juce::ModifierKeys(), ' ');
    const juce::KeyPress undoKey('z', juce::ModifierKeys::commandModifier, 0);
    const juce::KeyPress selectAll('a', juce::ModifierKeys::commandModifier, 0);
    ShortcutManager shortcuts;
    RecordingMainWindow app;
    canvas->editor.getCardKeyboard().setShortcutManager(&shortcuts);
    host().setApp(&app, nullptr);
    for (const bool canvasInMainWindow : {true, false}) {
        if (canvasInMainWindow)
            app.addAndMakeVisible(canvas->editor);
        else
            app.removeChildComponent(&canvas->editor);
        app.received.clear();
        openFromCard(a);
        auto& window = *host().getWindow();
        EXPECT_TRUE(dispatchKey(window, host().getBody()->getCurve(), space));
        EXPECT_TRUE(dispatchKey(window, window, undoKey)) << "no control has the keyboard";
        EXPECT_FALSE(dispatchKey(window, host().getBody()->getCurve(), selectAll)) << "the canvas selection's own";
        synth::test::waitUntil([&] { return app.received.size() == 2u; });
        EXPECT_EQ(app.received.size(), 2u) << "canvas in the main window: " << canvasInMainWindow;
        host().close();
    }
    canvas->editor.getCardKeyboard().setShortcutManager(nullptr);
}

TEST_F(AllEqs, TheWindowOpensWhereItWasLeft) {
    const auto folder = synth::test::uniqueTempPath("all-eqs-bounds", "");
    juce::PropertiesFile::Options options;
    options.applicationName = "AllEqsTest";
    options.folderName = folder.getFullPathName();
    options.filenameSuffix = "settings";
    juce::ApplicationProperties settings;
    settings.setStorageParameters(options);
    host().setApp(nullptr, &settings);

    openFromCard(a);
    // Its own size, or as much of it as fits on this machine's display (12 px clear of the display's edges).
    auto& window = *host().getWindow();
    auto& shell = window.getShell();
    const int frameWidth = window.getWidth() - shell.getWidth(), frameHeight = window.getHeight() - shell.getHeight();
    juce::Rectangle<int> intended(synth::ui::AllEqsShell::kBodyWidth + synth::ui::AllEqsTrackList::kWidth + frameWidth,
                                  synth::ui::AllEqsShell::kBodyHeight + synth::ui::AllEqsToolbar::kHeight +
                                      synth::ui::AllEqsEditLine::kRoom + frameHeight);
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr)
        intended = intended.constrainedWithin(canvas->editor.getParentMonitorArea().reduced(12));
    EXPECT_EQ(shell.getWidth(), intended.getWidth() - frameWidth);
    EXPECT_EQ(shell.getHeight(), intended.getHeight() - frameHeight);

    window.setBounds(0, 0, 1000, 526); // what a 1024 px wide display leaves it
    EXPECT_TRUE(shell.getListPane().isShown());
    EXPECT_EQ(host().getBody()->getWidth(), shell.getWidth() - synth::ui::AllEqsTrackList::kWidth);
    EXPECT_GE(host().getBody()->getWidth(), EQWindow::kMinWidth);
    const juce::Rectangle<int> left(60, 70, 900, 560);
    host().getWindow()->setBounds(left);
    host().close();
    openFromCard(b);
    EXPECT_EQ(host().getWindow()->getBounds(), left);

    host().getWindow()->setBounds(-90000, -90000, 900, 560);
    host().close();
    openFromCard(b);
    if (!juce::Desktop::getInstance().getDisplays().displays.isEmpty())
        EXPECT_GT(host().getWindow()->getX(), -90000) << "a place on no display is not used";
    host().close();
    host().setApp(nullptr, nullptr);
    settings.closeFiles();
    folder.deleteRecursively();
}

TEST_F(AllEqs, ANativeWindowIsNeverMadeWithoutADisplay) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() != nullptr)
        GTEST_SKIP() << "only a machine with no display shows this";
    AllEqsHost::setCreatesNativeWindowsForTest(true);
    openFromCard(a);
    EXPECT_EQ(host().getWindow(), nullptr);
}

TEST_F(AllEqs, TheCanvasTakesTheWindowWithIt) {
    openFromCard(a);
    const juce::Component::SafePointer<AllEqsWindow> window(host().getWindow());
    host().showEq(uuid(b)); // and a switch still on its way
    canvas.reset();
    EXPECT_EQ(window.getComponent(), nullptr);
    synth::test::flushMessageQueue();
}

// ---- The previous / next keys, and the glide, over the whole app ----

namespace {
using synth::test::AllEqsAppRig;

const juce::KeyPress kNext(']', juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kPrevious('[', juce::ModifierKeys::commandModifier, 0);

/** `key` as it climbs from the curve to the window. */
void onTheCurve(AllEqsAppRig& rig, const juce::KeyPress& key) {
    for (juce::Component* target = &rig.host().getBody()->getCurve(); target != nullptr;
         target = target->getParentComponent())
        if (target->keyPressed(key))
            break;
    synth::test::flushMessageQueue();
}
} // namespace

TEST(AllEqsStepKeys, TheyWalkTheListAndStopAtItsEnds) {
    AllEqsAppRig rig;
    rig.open(0);
    onTheCurve(rig, kPrevious);
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(0)) << "no wrap";
    onTheCurve(rig, kNext);
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(1));
    onTheCurve(rig, kNext);
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(1));
    onTheCurve(rig, kPrevious);
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(0));
}

TEST(AllEqsStepKeys, TwoPressesBeforeTheSwitchHappensMoveTwo) {
    AllEqsAppRig rig;
    rig.app->simulateAddAudioTrackClick();
    synth::test::flushMessageQueue();
    rig.open(0);
    ASSERT_TRUE(rig.host().stepEq(1));
    ASSERT_TRUE(rig.host().stepEq(1));
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(2));
}

TEST(AllEqsStepKeys, ARebindMovesThemAndTheFilterNeverTypesABracket) {
    AllEqsAppRig rig;
    rig.open(0);
    auto& shell = rig.host().getWindow()->getShell();
    ASSERT_TRUE(shell.onFilterKey);
    EXPECT_TRUE(shell.onFilterKey(kNext));
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(1));
    rig.app->getShortcutManager().setBinding("allEqsPrevious", juce::KeyPress('j', juce::ModifierKeys(), 0));
    EXPECT_FALSE(shell.onFilterKey(kPrevious)) << "no longer the key";
    onTheCurve(rig, juce::KeyPress('j', juce::ModifierKeys(), 0));
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(0));
    rig.app->getShortcutManager().setBinding("allEqsPrevious", kPrevious);
}

TEST(AllEqsStepKeys, TheyDoNothingWithNoWindow) {
    AllEqsAppRig rig;
    EXPECT_FALSE(rig.host().stepEq(1));
    EXPECT_EQ(rig.host().getWindow(), nullptr);
}

class AllEqsStepKeysFocus : public NeedsDisplayTest {};

TEST_F(AllEqsStepKeysFocus, FromTheFilterFieldTheKeySwitchesAndTypesNothing) {
    AllEqsAppRig rig(/*native*/ true);
    rig.open(0);
    auto& filter = rig.host().getWindow()->getShell().getList().getFilter();
    filter.grabKeyboardFocus();
    if (!synth::test::waitUntil([&] { return filter.hasKeyboardFocus(true); }, 3000))
        GTEST_SKIP() << "this session gives test windows no keyboard focus";
    rig.host().getWindow()->getPeer()->handleKeyPress(kNext);
    synth::test::flushMessageQueue();
    EXPECT_EQ(rig.host().getEditedEq(), rig.uuid(1));
    EXPECT_TRUE(rig.host().getWindow()->getShell().getList().getFilter().getText().isEmpty());
}

class AllEqsClosingFocus : public NeedsDisplayTest {};

TEST_F(AllEqsClosingFocus, TheKeysGoBackToWhereTheyWereUnlessTheUserWentOnElsewhere) {
    AllEqsAppRig rig(/*native*/ true);
    juce::TextButton opener("Opener"), elsewhere("Elsewhere");
    for (auto* button : {&opener, &elsewhere}) {
        button->setBounds(0, 0, 80, 30);
        button->addToDesktop(0);
        button->setVisible(true);
    }
    // Asked again while it waits: a test process beside this one can take the screen's focus for a moment.
    const auto takeKeys = [](juce::Component& c) {
        return synth::test::waitUntil(
            [&c] {
                if (!c.hasKeyboardFocus(true)) {
                    c.toFront(true);
                    c.grabKeyboardFocus();
                }
                return c.hasKeyboardFocus(true);
            },
            3000);
    };
    if (!takeKeys(opener))
        GTEST_SKIP() << "this session gives test windows no keyboard focus";
    rig.host().showForChannel({}, &opener);
    ASSERT_NE(rig.host().getWindow(), nullptr);
    ASSERT_TRUE(takeKeys(rig.host().getWindow()->getShell().getToolbar().getListButton()));
    rig.host().getWindow()->closeButtonPressed();
    const bool wentBack = synth::test::waitUntil([&] { return opener.hasKeyboardFocus(true); }, 3000);
    if (!wentBack && !juce::Process::isForegroundProcess())
        GTEST_SKIP() << "another process took the keyboard";
    EXPECT_TRUE(wentBack);

    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.window() == nullptr; }, 3000));
    rig.host().showForChannel({}, &opener);
    ASSERT_NE(rig.host().getWindow(), nullptr);
    ASSERT_TRUE(takeKeys(rig.host().getWindow()->getShell().getToolbar().getListButton()));
    ASSERT_TRUE(takeKeys(elsewhere));
    rig.host().getWindow()->closeButtonPressed();
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.window() == nullptr; }, 3000));
    EXPECT_FALSE(opener.hasKeyboardFocus(true)) << "it stays with the window the user went on in";
}

class AllEqsCurveSwitchOnScreen : public NeedsDisplayTest {};

TEST_F(AllEqsCurveSwitchOnScreen, ASwitchGlidesAndAFirstOpenDoesNot) {
    AllEqsAppRig rig(/*native*/ true);
    rig.open(0);
    ASSERT_NE(rig.host().getBody(), nullptr);
    EXPECT_FALSE(rig.host().getBody()->getCurve().getSwitchGlideForTest().isAnimating());
    if (!synth::test::waitUntil([&] { return rig.host().getBody()->getCurve().isShowing(); }, 3000))
        GTEST_SKIP() << "this session shows no test windows";
    rig.host().showEq(rig.uuid(1));
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.host().getEditedEq() == rig.uuid(1); }, 1000));
    EXPECT_TRUE(rig.host().getBody()->getCurve().getSwitchGlideForTest().isAnimating());
}
