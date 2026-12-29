// The app-wide keyboard focus-region framework (Source/UI/Layout/FocusRegion.h) — Tab/Shift+Tab
// cycling between whichever regions are currently open, plus two direct-focus shortcuts
// (Cmd+Shift+T/L) that open a closed target first. Module-library
// and timeline-track-header navigation WITHIN a region are NOT covered here.
//
// Two layers of test, matching the split FocusRegion.h's own header comment calls out:
//
//  1. FocusRegionRegistryTest — the registry's PURE decision logic (regionContaining,
//     nextOpenRegionId, focusRegionById's open-before-focus behaviour), built with plain
//     juce::Component stand-ins. None of this needs a native peer or real OS keyboard focus, so it
//     is exercised directly rather than through MainComponent.
//  2. FocusRegionMainComponentTest — the production wiring: which regions MainComponent actually
//     registers, welcome-screen suppression of Tab-cycling, and the two direct-focus commands
//     opening a closed region before dispatching. A real grabKeyboardFocus() needs a native peer
//     this suite has never created (see FocusArbitrationTests.cpp's SurfaceResolverRealFocus for the
//     same constraint), so these tests pin the OBSERVABLE side effects (region open/closed state,
//     command active/inactive, keyPressed's return value) rather than asserting real focus moved.

#include "../../TestSettingsHelpers.h"
#include "../../TestWait.h"
#include "AI/AIProvider.h"
#include "MainComponent/MainComponent.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/Chrome/Toast/ToastComponent.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Layout/FocusRegion.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Timeline/TimelinePanelComponent/AddTrackPicker.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

// ============================================================================
// 1. FocusRegionRegistry — pure logic, no MainComponent involved.
// ============================================================================

TEST(FocusRegionRegistryTest, RegionContainingFindsRootOrDescendantNeverAStranger) {
    juce::Component libraryRoot, canvasRoot, libraryChild, stranger;
    libraryRoot.addChildComponent(libraryChild);

    synth::ui::FocusRegionRegistry reg;
    reg.addRegion({"library", &libraryRoot, nullptr, nullptr});
    reg.addRegion({"canvas", &canvasRoot, nullptr, nullptr});

    EXPECT_EQ(reg.regionContaining(&libraryRoot), reg.findById("library"));
    EXPECT_EQ(reg.regionContaining(&libraryChild), reg.findById("library"))
        << "focus on a DESCENDANT of a region's root still counts as being in that region";
    EXPECT_EQ(reg.regionContaining(&canvasRoot), reg.findById("canvas"));
    EXPECT_EQ(reg.regionContaining(&stranger), nullptr);
    EXPECT_EQ(reg.regionContaining(nullptr), nullptr);
}

// Regions can NEST -- production has Mod Matrix as a child component of the Graph Canvas -- so
// regionContaining must prefer the MOST SPECIFIC match (the region whose root is itself contained by
// the other candidate's root), never just the first one registered that happens to contain the
// component. Otherwise focus inside the Mod Matrix would always be reported as "canvas".
TEST(FocusRegionRegistryTest, RegionContainingPrefersTheMostSpecificNestedRegion) {
    juce::Component canvasRoot, modMatrixRoot, modMatrixChild;
    canvasRoot.addChildComponent(modMatrixRoot);
    modMatrixRoot.addChildComponent(modMatrixChild);

    synth::ui::FocusRegionRegistry reg;
    // Registered in the SAME order production uses: the outer region ("canvas") before the nested
    // one ("modMatrix") -- if regionContaining just returned the first match, this would fail.
    reg.addRegion({"canvas", &canvasRoot, nullptr, nullptr});
    reg.addRegion({"modMatrix", &modMatrixRoot, nullptr, nullptr});

    EXPECT_EQ(reg.regionContaining(&modMatrixRoot), reg.findById("modMatrix"));
    EXPECT_EQ(reg.regionContaining(&modMatrixChild), reg.findById("modMatrix"))
        << "a descendant of the NESTED region must resolve to the nested region, not the outer one";
    EXPECT_EQ(reg.regionContaining(&canvasRoot), reg.findById("canvas"))
        << "focus on the outer root itself (not inside the nested region) still resolves to the outer one";
}

// A DetachedPanelWindow owns its OWN FocusRegionRegistry, separate from MainComponent's -- Tab
// inside it must cycle only its own region(s). Modeled here as two plain registries (no need for a
// real DetachedPanelWindow to prove the pure logic never crosses); DetachedPanelWindowTests.cpp's
// TabCyclesOnlyItsOwnOneRegionRegistry is the real-class version, and FocusRegionMainComponentTest
// below proves the DOCKED side's registry drops the region while detached
// (see docs/mixer/panel.md).
TEST(FocusRegionRegistryTest, TwoIndependentRegistriesNeverCrossResolve) {
    juce::Component dockedRoot, detachedRoot;
    synth::ui::FocusRegionRegistry dockRegistry;
    dockRegistry.addRegion({"canvas", &dockedRoot, nullptr, nullptr});
    synth::ui::FocusRegionRegistry windowRegistry;
    windowRegistry.addRegion({"mixer", &detachedRoot, nullptr, nullptr});

    EXPECT_EQ(dockRegistry.regionContaining(&detachedRoot), nullptr)
        << "a component only in the OTHER registry must never resolve here";
    EXPECT_EQ(windowRegistry.regionContaining(&dockedRoot), nullptr);

    EXPECT_EQ(dockRegistry.nextOpenRegionId({}, true), "canvas");
    EXPECT_EQ(windowRegistry.nextOpenRegionId({}, true), "mixer");
}

TEST(FocusRegionRegistryTest, NullIsOpenMeansAlwaysOpen) {
    juce::Component root;
    synth::ui::FocusRegion region{"canvas", &root, nullptr, nullptr};
    EXPECT_TRUE(region.isCurrentlyOpen());
}

// The key contract: Tab-cycling only ever visits regions
// that are currently OPEN, skipping closed ones entirely, and wraps at both ends.
TEST(FocusRegionRegistryTest, NextOpenRegionIdSkipsClosedRegionsAndWrapsBothWays) {
    synth::ui::FocusRegionRegistry reg;
    juce::Component a, b, c, d;
    bool bOpen = false;
    reg.addRegion({"a", &a, nullptr, nullptr});               // always open
    reg.addRegion({"b", &b, [&] { return bOpen; }, nullptr}); // CLOSED
    reg.addRegion({"c", &c, [] { return true; }, nullptr});   // open
    reg.addRegion({"d", &d, nullptr, nullptr});               // always open

    // Open regions, in registration order: a, c, d ("b" is skipped entirely).
    EXPECT_EQ(reg.nextOpenRegionId("a", true), "c");
    EXPECT_EQ(reg.nextOpenRegionId("c", true), "d");
    EXPECT_EQ(reg.nextOpenRegionId("d", true), "a") << "wraps forward past the end";
    EXPECT_EQ(reg.nextOpenRegionId("a", false), "d") << "wraps backward past the start";
    EXPECT_EQ(reg.nextOpenRegionId("d", false), "c");
    EXPECT_EQ(reg.nextOpenRegionId("c", false), "a");

    // Opening "b" splices it back into the cycle at its registered position.
    bOpen = true;
    EXPECT_EQ(reg.nextOpenRegionId("a", true), "b");
    EXPECT_EQ(reg.nextOpenRegionId("b", true), "c");
}

TEST(FocusRegionRegistryTest, CurrentIdNamingAClosedOrUnknownRegionFallsBackToTheEdge) {
    synth::ui::FocusRegionRegistry reg;
    juce::Component a, b;
    bool bOpen = false;
    reg.addRegion({"a", &a, nullptr, nullptr});
    reg.addRegion({"b", &b, [&] { return bOpen; }, nullptr});

    // "b" doesn't appear in the open list, so it can never be found as "current" -- same as an
    // empty/unknown id, this starts at the edge rather than crashing or looping.
    EXPECT_EQ(reg.nextOpenRegionId("b", true), "a");
    EXPECT_EQ(reg.nextOpenRegionId("", true), "a");
    EXPECT_EQ(reg.nextOpenRegionId("", false), "a") << "only one region is open, so both directions land on it";
    EXPECT_EQ(reg.nextOpenRegionId("no-such-id", true), "a");
}

TEST(FocusRegionRegistryTest, EveryRegionClosedAnswersAnEmptyString) {
    synth::ui::FocusRegionRegistry reg;
    juce::Component a;
    reg.addRegion({"a", &a, [] { return false; }, nullptr});
    EXPECT_TRUE(reg.nextOpenRegionId("", true).isEmpty());
    EXPECT_TRUE(reg.nextOpenRegionId("", false).isEmpty());
}

TEST(FocusRegionRegistryTest, EmptyRegistryAnswersAnEmptyString) {
    synth::ui::FocusRegionRegistry reg;
    EXPECT_TRUE(reg.nextOpenRegionId("", true).isEmpty());
}

// The direct-focus shortcuts' contract: opening a CLOSED region calls its `open` callback exactly
// once before focusing it.
TEST(FocusRegionRegistryTest, FocusRegionByIdOpensAClosedRegionBeforeFocusing) {
    synth::ui::FocusRegionRegistry reg;
    juce::Component root;
    bool open = false;
    int openCalls = 0;
    reg.addRegion({"x", &root, [&] { return open; },
                   [&] {
                       open = true;
                       ++openCalls;
                   }});

    EXPECT_TRUE(reg.focusRegionById("x"));
    EXPECT_EQ(openCalls, 1);
    EXPECT_TRUE(open);
}

// An already-open region's `open` callback must never fire -- opening something that's already
// open would be a surprising side effect (and, for a real toolbar toggle, would CLOSE it instead).
TEST(FocusRegionRegistryTest, FocusRegionByIdOnAnAlreadyOpenRegionNeverCallsOpen) {
    synth::ui::FocusRegionRegistry reg;
    juce::Component root;
    int openCalls = 0;
    reg.addRegion({"x", &root, [] { return true; }, [&] { ++openCalls; }});

    EXPECT_TRUE(reg.focusRegionById("x"));
    EXPECT_EQ(openCalls, 0);
}

// A region with no `open` callback at all (Canvas: null isOpen; Mod Matrix: no direct-focus
// shortcut targets it) must not crash when asked to focus it while closed.
TEST(FocusRegionRegistryTest, FocusRegionByIdWithNoOpenCallbackStillFocusesAClosedRegion) {
    synth::ui::FocusRegionRegistry reg;
    juce::Component root;
    reg.addRegion({"x", &root, [] { return false; }, nullptr});
    EXPECT_TRUE(reg.focusRegionById("x"));
}

TEST(FocusRegionRegistryTest, FocusRegionByIdUnknownIdReturnsFalse) {
    synth::ui::FocusRegionRegistry reg;
    juce::Component root;
    reg.addRegion({"x", &root, nullptr, nullptr});
    EXPECT_FALSE(reg.focusRegionById("nope"));
}

// The transient stop (the action toast): Tab from any region enters it while it is live, Tab from inside it goes on
// after the region focus came from, and while it is not live the cycle is the plain region cycle.
namespace {
struct TransientStopRig {
    juce::Component parent, a, b, c, stopRoot, stopButton;
    synth::ui::FocusRegionRegistry reg;
    bool live = true;
    std::vector<juce::String> focused;
    juce::Component* enteredFrom = nullptr;
    int entries = 0;
    TransientStopRig() {
        for (auto* comp : {&a, &b, &c, &stopRoot})
            parent.addAndMakeVisible(*comp);
        stopRoot.addAndMakeVisible(stopButton);
        reg.addRegion({"a", &a, nullptr, nullptr});
        reg.addRegion({"b", &b, nullptr, nullptr});
        reg.addRegion({"c", &c, nullptr, nullptr});
        reg.onRegionFocused = [this](const juce::String& id) { focused.push_back(id); };
        reg.setTransientStop({&stopRoot, [this] { return live; },
                              [this](juce::Component* from) {
                                  enteredFrom = from;
                                  ++entries;
                              }});
    }
};
} // namespace

TEST(FocusRegionRegistryTest, TabFromEveryRegionEntersALiveTransientStopInBothDirections) {
    TransientStopRig rig;
    for (auto* from : {&rig.a, &rig.b, &rig.c})
        for (const bool forward : {true, false}) {
            rig.entries = 0;
            EXPECT_TRUE(rig.reg.shouldEnterTransientStop(from));
            EXPECT_TRUE(rig.reg.cycleFocusFrom(from, forward));
            EXPECT_EQ(rig.entries, 1);
            EXPECT_EQ(rig.enteredFrom, from);
        }
    EXPECT_TRUE(rig.focused.empty()) << "no region took focus while the stop was entered";
}

TEST(FocusRegionRegistryTest, TabFromInsideTheTransientStopContinuesAfterTheRegionItCameFrom) {
    TransientStopRig rig;
    ASSERT_TRUE(rig.reg.cycleFocusFrom(&rig.b, true));
    EXPECT_FALSE(rig.reg.shouldEnterTransientStop(&rig.stopButton));
    EXPECT_TRUE(rig.reg.cycleFocusFrom(&rig.stopButton, true));
    ASSERT_EQ(rig.focused.size(), 1u);
    EXPECT_EQ(rig.focused.back(), "c");

    rig.focused.clear();
    ASSERT_TRUE(rig.reg.cycleFocusFrom(&rig.b, false));
    EXPECT_TRUE(rig.reg.cycleFocusFrom(&rig.stopButton, false));
    EXPECT_EQ(rig.focused.back(), "a") << "Shift+Tab goes before the region it came from";
}

TEST(FocusRegionRegistryTest, TabFromInsideTheStopWithItsOriginGoneStartsTheCycleAtTheEdge) {
    TransientStopRig rig;
    auto origin = std::make_unique<juce::Component>();
    ASSERT_TRUE(rig.reg.cycleFocusFrom(origin.get(), true));
    origin.reset();
    EXPECT_TRUE(rig.reg.cycleFocusFrom(&rig.stopButton, true));
    EXPECT_EQ(rig.focused.back(), "a");
}

TEST(FocusRegionRegistryTest, ATransientStopThatIsNotLiveLeavesTheCycleAlone) {
    TransientStopRig rig;
    rig.live = false;
    EXPECT_FALSE(rig.reg.shouldEnterTransientStop(&rig.a));
    EXPECT_TRUE(rig.reg.cycleFocusFrom(&rig.a, true));
    EXPECT_EQ(rig.focused.back(), "b");
    EXPECT_EQ(rig.entries, 0);
}

TEST(FocusRegionRegistryTest, ClearingTheRegionsKeepsTheTransientStop) {
    TransientStopRig rig;
    rig.reg.clear();
    EXPECT_TRUE(rig.reg.shouldEnterTransientStop(&rig.a));
}

// ============================================================================
// 2. Production wiring: what MainComponent actually registers, welcome-screen suppression, and the
//    two direct-focus commands.
// ============================================================================

namespace {

// Never touches the network -- mirrors FocusArbitrationTests.cpp's FocusMockProvider exactly (this
// codebase's convention is a small per-file mock rather than a shared test-only library).
class FocusRegionMockProvider : public synth::AIProvider {
public:
    juce::String getProviderName() const override { return "FocusRegionMock"; }
    void fetchAvailableModels(std::function<void(const juce::StringArray&, bool)> callback) override {
        if (callback)
            callback({}, true);
    }
    RequestId sendPrompt(const std::vector<Message>&, CompletionCallback callback, const juce::var&,
                         std::function<void(const juce::String&)> = {}) override {
        if (callback)
            callback(AIResponse{false, {}, {}, {}});
        return {};
    }
    void cancel(RequestId) override {}
    void setModel(const juce::String&) override {}
    juce::String getCurrentModel() const override { return {}; }
    void setRequestTimeoutMs(int timeoutMs) override { requestTimeoutMs = timeoutMs; }
    int getRequestTimeoutMs() const override { return requestTimeoutMs; }

private:
    int requestTimeoutMs = 240000;
};

// The real on-disk settings file and the save/restore guard around it live in
// Tests/TestSettingsHelpers.h -- one copy for every test that opens it.
using synth::test::PersistedKeysGuard;
using synth::test::userSettingsTestOptions;

void writePref(const char* key, const char* value) {
    juce::ApplicationProperties props;
    props.setStorageParameters(userSettingsTestOptions());
    if (auto* settings = props.getUserSettings()) {
        settings->setValue(key, value);
        settings->saveIfNeeded();
    }
}

// True when getCommandInfo reports `cmdId` as enabled -- mirrors FocusArbitrationTests.cpp's
// commandIsActive() exactly.
bool commandIsActive(MainComponent& mc, juce::CommandID cmdId) {
    juce::ApplicationCommandInfo info(cmdId);
    mc.getCommandInfo(cmdId, info);
    return (info.flags & juce::ApplicationCommandInfo::isDisabled) == 0;
}

} // namespace

// The launch overlay always shows at construction (no opt-out); tests that need it out of the way
// hide it the same way MainComponent::hideWelcomeScreen() does.
static void hideWelcomeScreen(MainComponent& mc) {
    if (auto* ws = mc.getWelcomeScreenForTest())
        ws->setVisible(false);
}

class FocusRegionMainComponentTest : public ::testing::Test {
protected:
    void SetUp() override {
        // DetachingAPanelDropsItFromMainComponentsRegistryUntilRedocked (below) detaches
        // the real timeline host against a real MainComponent, which persists "timelineWindowBounds"
        // into the same real on-disk settings file every other key here already guards.
        // "bottomDockActiveTab" is pinned too: another test's Mixer tab left in the shared settings file made the
        // timeline panel invisible here (the TSAN job runs shards in an order that exposes it).
        guard_.emplace(juce::StringArray{"librarySidebarVisible", "bottomDockVisible", "aiPanelVisible",
                                         "timelineWindowBounds", "bottomDockActiveTab"});
        // A known baseline every test in this fixture starts from: Library open, Toolbar/Canvas always open,
        // Timeline/AI Panel/Mod Matrix closed -- i.e. exactly "toolbar" + "library" + "canvas" open
        // at construction.
        writePref("librarySidebarVisible", "1");
        writePref("bottomDockVisible", "0");
        writePref("aiPanelVisible", "0");
        writePref("bottomDockActiveTab", "timeline");
    }
    void TearDown() override { guard_.reset(); }

private:
    std::optional<PersistedKeysGuard> guard_;
};

// The registry MainComponent builds must be exactly the documented regions, in the documented Tab-cycle order
// (Toolbar, Library, Canvas toolbar, Canvas, Dock tabs, Timeline, Routing pane, Scale pane, Mixer, Controllers, AI
// Panel, Undo History, Mod Matrix, Status bar).
TEST_F(FocusRegionMainComponentTest, RegistersExactlyTheDocumentedRegionsInOrder) {
    // The mixer panel joined as a 7th region, registered right after "timeline" -- the two
    // share one dock (one tab visible at a time), so it belongs next to the region it splits from,
    // not appended at the end (see MixerFocusRegionTests.cpp for the two regions' open predicates).
    // "midiRemote" joined as an 8th region the same way, right after "mixer" -- all three
    // share the one dock now.
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    juce::StringArray ids;
    for (const auto& region : mc.getFocusRegionsForTest().getRegions())
        ids.add(region.id);
    EXPECT_EQ(ids, juce::StringArray({"toolbar", "library", "canvasToolbar", "canvas", "dockTabs", "timeline",
                                      "timelineRouting", "scaleAssist", "mixer", "midiRemote", "aiPanel", "undoHistory",
                                      "modMatrix", "statusBar"}));

    // Every region's root must actually be the live component it claims to wrap.
    auto& regs = mc.getFocusRegionsForTest();
    EXPECT_EQ(regs.findById("toolbar")->root, &mc.getToolbar());
    EXPECT_EQ(regs.findById("canvas")->root, &mc.getGraphEditor());
    EXPECT_EQ(regs.findById("dockTabs")->root, &mc.getBottomDock().getTabStripFocus());
    EXPECT_EQ(regs.findById("timeline")->root, &mc.getTimelinePanel());
    EXPECT_EQ(regs.findById("timelineRouting")->root, &mc.getTimelinePanel().getRoutingPane());
    EXPECT_EQ(regs.findById("scaleAssist")->root, &mc.getTimelinePanel().getPianoRoll().getScaleAssistPanel());
    EXPECT_EQ(regs.findById("mixer")->root, &mc.getBottomDock().getMixerPanel());
    EXPECT_EQ(regs.findById("midiRemote")->root, &mc.getBottomDock().getMidiRemotePanel());
    EXPECT_EQ(regs.findById("aiPanel")->root, &mc.getAiChatComponent());
    EXPECT_EQ(regs.findById("modMatrix")->root, &mc.getGraphEditor().getModMatrix());
}

// Mod Matrix is a CHILD component of the Graph Canvas in production (GraphEditor owns a
// ModMatrixComponent member), so the two regions NEST. regionContaining must resolve focus inside
// the Mod Matrix to "modMatrix", never falling back to the outer "canvas" match -- see
// FocusRegionRegistry::regionContaining's nesting note and GraphEditor::paintOverChildren's matching
// double-outline guard.
TEST_F(FocusRegionMainComponentTest, RegionContainingResolvesTheNestedModMatrixNotTheOuterCanvas) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    auto& regs = mc.getFocusRegionsForTest();
    auto& modMatrix = mc.getGraphEditor().getModMatrix();

    ASSERT_TRUE(mc.getGraphEditor().isParentOf(&modMatrix)) << "production nesting assumption";
    EXPECT_EQ(regs.regionContaining(&modMatrix), regs.findById("modMatrix"));
    EXPECT_EQ(regs.regionContaining(&mc.getGraphEditor()), regs.findById("canvas"));
}

// grabKeyboardFocus() on a region root only lands ON that root deterministically if the root itself
// has opted into keyboard focus; otherwise juce::Component descends into children by Y/X POSITION
// (not by which child wants focus), which is fragile to depend on for a container whose layout can
// change. Every region root must opt in explicitly -- this is a real regression guard for a bug
// class that would otherwise pass every other test in this file (none of them create a native peer,
// so a real grabKeyboardFocus() call is never exercised end-to-end here).
TEST_F(FocusRegionMainComponentTest, EveryRegionRootWantsKeyboardFocusItself) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    for (const auto& region : mc.getFocusRegionsForTest().getRegions())
        EXPECT_TRUE(region.root->getWantsKeyboardFocus()) << "region \"" << region.id << "\" root";
}

// The acceptance criterion, exercised against the REAL registered regions and real
// isLibraryVisible/isBottomDockVisible-backed getters (no fake Components involved): Tab-cycling only
// ever visits what's open, and opening a previously-closed region splices it back into the cycle.
TEST_F(FocusRegionMainComponentTest, TabCycleOnlyVisitsOpenRegionsAndWraps) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    auto& regs = mc.getFocusRegionsForTest();

    ASSERT_TRUE(mc.isLibraryConfiguredVisible());
    ASSERT_FALSE(mc.isBottomDockConfiguredVisible());
    ASSERT_FALSE(mc.isAiPanelConfiguredVisible());
    ASSERT_FALSE(mc.getGraphEditor().isModMatrixVisible());

    // "toolbar", "library", "canvasToolbar" and "canvas" are open (Toolbar has no closed state, same as Canvas) --
    // everything else is skipped.
    EXPECT_EQ(regs.nextOpenRegionId("toolbar", true), "library");
    EXPECT_EQ(regs.nextOpenRegionId("library", true), "canvasToolbar");
    EXPECT_EQ(regs.nextOpenRegionId("canvasToolbar", true), "canvas");
    EXPECT_EQ(regs.nextOpenRegionId("canvas", true), "statusBar") << "skipping the closed ones";
    EXPECT_EQ(regs.nextOpenRegionId("statusBar", true), "toolbar") << "wraps forward";
    EXPECT_EQ(regs.nextOpenRegionId("toolbar", false), "statusBar") << "wraps backward too";
    EXPECT_EQ(regs.nextOpenRegionId("statusBar", false), "canvas");

    // Opening the timeline (via the real command, not a fake) adds the dock's tab strip and then the
    // timeline panel at their registered positions.
    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::focusTimeline, false));
    ASSERT_TRUE(mc.isBottomDockConfiguredVisible());
    EXPECT_EQ(regs.nextOpenRegionId("canvas", true), "dockTabs");
    EXPECT_EQ(regs.nextOpenRegionId("dockTabs", true), "timeline");
    EXPECT_EQ(regs.nextOpenRegionId("timeline", true), "statusBar") << "the status bar is last";
}

// The routing pane is a Tab stop right after the track list, only while the side pane is open on the Timeline; the
// scale pane (inside the piano roll) only while the roll shows it. Shift+Tab reverses.
TEST_F(FocusRegionMainComponentTest, TabVisitsTheRoutingPaneAfterTheTimelineOnlyWhileItIsOpen) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    auto& regs = mc.getFocusRegionsForTest();

    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::focusTimeline, false));
    mc.getTimelinePanel().getSidePane().setOpen(false);
    EXPECT_EQ(regs.nextOpenRegionId("timeline", true), "statusBar") << "closed side pane: no routing stop";
    EXPECT_FALSE(regs.findById("timelineRouting")->isCurrentlyOpen());

    mc.getTimelinePanel().getSidePane().setOpen(true);
    EXPECT_EQ(regs.nextOpenRegionId("timeline", true), "timelineRouting");
    EXPECT_EQ(regs.nextOpenRegionId("timelineRouting", true), "statusBar") << "no scale pane while no clip is open";
    EXPECT_EQ(regs.nextOpenRegionId("statusBar", false), "timelineRouting") << "Shift+Tab reverses";
    EXPECT_EQ(regs.nextOpenRegionId("timelineRouting", false), "timeline");
    EXPECT_FALSE(regs.findById("scaleAssist")->isCurrentlyOpen());
}

// Tab and Shift+Tab dispatch successfully (there is always at least Library+Canvas open) when the
// welcome screen isn't in the way.
TEST_F(FocusRegionMainComponentTest, KeyPressedTabDispatchesSuccessfullyWhenNotSuppressed) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_NE(mc.getWelcomeScreenForTest(), nullptr);
    ASSERT_FALSE(mc.getWelcomeScreenForTest()->isVisible());

    const juce::KeyPress tab(juce::KeyPress::tabKey, juce::ModifierKeys::noModifiers, 0);
    const juce::KeyPress shiftTab(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
    EXPECT_TRUE(mc.keyPressed(tab));
    EXPECT_TRUE(mc.keyPressed(shiftTab));
}

// Tab-cycling is suppressed entirely while the launch overlay is up front.
TEST_F(FocusRegionMainComponentTest, TabCyclingSuppressedWhileWelcomeScreenIsVisible) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_NE(mc.getWelcomeScreenForTest(), nullptr);
    ASSERT_FALSE(mc.getWelcomeScreenForTest()->isVisible()) << "hidden explicitly after construction";
    EXPECT_TRUE(commandIsActive(mc, AppCommands::focusNextRegion));
    EXPECT_TRUE(commandIsActive(mc, AppCommands::focusPrevRegion));

    mc.getWelcomeScreenForTest()->setVisible(true);
    EXPECT_FALSE(commandIsActive(mc, AppCommands::focusNextRegion));
    EXPECT_FALSE(commandIsActive(mc, AppCommands::focusPrevRegion));

    // An inactive ApplicationCommand must REFUSE to invoke (tryToInvoke checks isCommandActive
    // before calling perform()) -- this is what makes the suppression a real no-op, not merely a
    // greyed-out menu row that still fires when reached by key.
    EXPECT_FALSE(mc.getCommandManager().invokeDirectly(AppCommands::focusNextRegion, false));
    EXPECT_FALSE(mc.getCommandManager().invokeDirectly(AppCommands::focusPrevRegion, false));

    // The full keyPressed() path agrees: a bare Tab reaching the sole dispatch point while the
    // overlay is up front is left unhandled (returns false) rather than swallowed.
    const juce::KeyPress tab(juce::KeyPress::tabKey, juce::ModifierKeys::noModifiers, 0);
    EXPECT_FALSE(mc.keyPressed(tab));

    // Hiding the overlay again un-suppresses both actions.
    mc.getWelcomeScreenForTest()->setVisible(false);
    EXPECT_TRUE(commandIsActive(mc, AppCommands::focusNextRegion));
    EXPECT_TRUE(commandIsActive(mc, AppCommands::focusPrevRegion));
}

// Cmd+Shift+T: opens the Timeline panel if it starts closed, then dispatches successfully. A real
// grabKeyboardFocus() needs a native peer this suite never creates (see
// FocusArbitrationTests.cpp's SurfaceResolverRealFocus), so this pins the OBSERVABLE open/dispatch
// side effects rather than asserting real OS focus moved.
TEST_F(FocusRegionMainComponentTest, CmdShiftTOpensTheTimelinePanelIfClosedThenDispatches) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_FALSE(mc.isBottomDockConfiguredVisible()) << "SetUp forced bottomDockVisible=0";

    const auto binding = mc.getShortcutManager().getBinding("focusTimeline");
    ASSERT_TRUE(binding.isValid());
    EXPECT_TRUE(mc.keyPressed(binding));
    // MainComponent::keyPressed dispatches via ApplicationCommandManager::invokeDirectly(id, true) --
    // ASYNCHRONOUSLY, like every other command it dispatches (see keyPressed's own loop) -- so
    // perform() runs on the next message-loop pump, not synchronously inside keyPressed() itself.
    synth::test::waitUntil([&] { return mc.isBottomDockConfiguredVisible(); });
    EXPECT_TRUE(mc.isBottomDockConfiguredVisible()) << "Cmd+Shift+T must open a closed Timeline panel";
}

// Cmd+Shift+T on an ALREADY-open Timeline must not close it (it is a focus command, not a toggle).
TEST_F(FocusRegionMainComponentTest, CmdShiftTOnAnAlreadyOpenTimelineLeavesItOpen) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::focusTimeline, false));
    ASSERT_TRUE(mc.isBottomDockConfiguredVisible());

    EXPECT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::focusTimeline, false));
    EXPECT_TRUE(mc.isBottomDockConfiguredVisible()) << "a second Focus Timeline must not toggle it closed";
}

// Cmd+Shift+L: same contract as Cmd+Shift+T, for the Library sidebar.
TEST_F(FocusRegionMainComponentTest, CmdShiftLOpensTheLibraryIfClosedThenDispatches) {
    writePref("librarySidebarVisible", "0"); // override this fixture's usual "starts open" baseline
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_FALSE(mc.isLibraryConfiguredVisible());

    const auto binding = mc.getShortcutManager().getBinding("focusLibrary");
    ASSERT_TRUE(binding.isValid());
    EXPECT_TRUE(mc.keyPressed(binding));
    synth::test::waitUntil([&] { return mc.isLibraryConfiguredVisible(); });
    EXPECT_TRUE(mc.isLibraryConfiguredVisible()) << "Cmd+Shift+L must open a closed Library sidebar";
}

TEST_F(FocusRegionMainComponentTest, CmdShiftLOnAnAlreadyOpenLibraryLeavesItOpen) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_TRUE(mc.isLibraryConfiguredVisible()) << "SetUp forced librarySidebarVisible=1";

    EXPECT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::focusLibrary, false));
    EXPECT_TRUE(mc.isLibraryConfiguredVisible()) << "a Focus Library on an already-open sidebar must not close it";
}

// Cmd+F opens the Library first if it is closed, exactly like Cmd+Shift+L above -- but it
// lands on the search field specifically (ModuleLibraryComponent::focusSearchField), not the
// region root, which is not observable headlessly (no native peer to grab real focus against; see
// FocusRegion.h's own comment on that constraint). "Opens if closed" is the one effect this test
// suite CAN observe end-to-end, so it is what's asserted here -- Tests/UI/Library/ModuleLibraryKeyboardNavTests.cpp
// covers the search-field-focused keyboard behaviour this shortcut is FOR.
TEST_F(FocusRegionMainComponentTest, CmdFOpensTheLibraryIfClosedThenDispatches) {
    writePref("librarySidebarVisible", "0"); // override this fixture's usual "starts open" baseline
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_FALSE(mc.isLibraryConfiguredVisible());

    const auto binding = mc.getShortcutManager().getBinding("focusLibrarySearch");
    ASSERT_TRUE(binding.isValid());
    EXPECT_TRUE(mc.keyPressed(binding));
    synth::test::waitUntil([&] { return mc.isLibraryConfiguredVisible(); });
    EXPECT_TRUE(mc.isLibraryConfiguredVisible()) << "Cmd+F must open a closed Library sidebar";
}

TEST_F(FocusRegionMainComponentTest, CmdFOnAnAlreadyOpenLibraryLeavesItOpen) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_TRUE(mc.isLibraryConfiguredVisible()) << "SetUp forced librarySidebarVisible=1";

    EXPECT_TRUE(mc.getCommandManager().invokeDirectly(AppCommands::focusLibrarySearch, false));
    EXPECT_TRUE(mc.isLibraryConfiguredVisible())
        << "a Focus Library Search on an already-open sidebar must not close it";
}

// Cmd+Shift+T/L/Cmd+F are NOT suppressed by the welcome screen -- only Tab-cycling is (per the
// task's own scope: "Suppress ALL TAB CYCLING while welcomeScreen_ is visible").
TEST_F(FocusRegionMainComponentTest, DirectFocusShortcutsAreNotSuppressedByTheWelcomeScreen) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_NE(mc.getWelcomeScreenForTest(), nullptr);
    mc.getWelcomeScreenForTest()->setVisible(true);

    EXPECT_TRUE(commandIsActive(mc, AppCommands::focusTimeline));
    EXPECT_TRUE(commandIsActive(mc, AppCommands::focusLibrary));
    EXPECT_TRUE(commandIsActive(mc, AppCommands::focusLibrarySearch));
}

// ============================================================================
// 3. Detach/redock re-runs MainComponent's own registration pass.
// ============================================================================

TEST_F(FocusRegionMainComponentTest, DetachingAPanelDropsItFromMainComponentsRegistryUntilRedocked) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_NE(mc.getFocusRegionsForTest().findById("timeline"), nullptr)
        << "docked by default -- the region must already be registered";

    // addToDesktop=false internally (DetachedPanelWindow's own contract) -- this never creates a
    // native peer, so it is safe on a headless CI runner exactly like every other detach test here.
    mc.getBottomDock().getTimelineHost().setDetached(true);
    EXPECT_EQ(mc.getFocusRegionsForTest().findById("timeline"), nullptr)
        << "a panel detached to its own window has nothing docked here to Tab-cycle to";

    mc.getBottomDock().getTimelineHost().setDetached(false);
    EXPECT_NE(mc.getFocusRegionsForTest().findById("timeline"), nullptr) << "redocking must re-register it";
}

// The Add Track shortcut shows the Timeline and opens the "Add Track" picker (headless: through the launcher's hook).
TEST_F(FocusRegionMainComponentTest, AddTrackCommandShowsTheTimelineAndOpensThePicker) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    hideWelcomeScreen(mc);
    ASSERT_FALSE(mc.isBottomDockConfiguredVisible());
    ASSERT_TRUE(commandIsActive(mc, AppCommands::openAddTrackMenu));

    std::unique_ptr<synth::ui::ModMatrixPicker> picker;
    synth::ui::test_hooks::addTrackPickerHookForTest() = [&picker](std::unique_ptr<synth::ui::ModMatrixPicker> p,
                                                                   juce::Rectangle<int>) { picker = std::move(p); };
    const bool ran = mc.getCommandManager().invokeDirectly(AppCommands::openAddTrackMenu, false);
    synth::ui::test_hooks::addTrackPickerHookForTest() = nullptr;

    EXPECT_TRUE(ran);
    EXPECT_TRUE(mc.isBottomDockConfiguredVisible()) << "a closed Timeline is opened first";
    ASSERT_NE(picker, nullptr);
    const auto texts = picker->getVisibleItemTextsForTest();
    EXPECT_NE(std::find(texts.begin(), texts.end(), juce::String("MIDI Track")), texts.end());
}

namespace {
// Runs the Add Track command with the launcher hook capturing the picker and the screen bounds it points at.
struct AddTrackCommandRun {
    std::unique_ptr<synth::ui::ModMatrixPicker> picker;
    juce::Rectangle<int> anchor;
    int opened = 0;
};

void armAddTrackHook(AddTrackCommandRun& run) {
    synth::ui::test_hooks::addTrackPickerHookForTest() = [&run](std::unique_ptr<synth::ui::ModMatrixPicker> p,
                                                                juce::Rectangle<int> anchor) {
        run.picker = std::move(p);
        run.anchor = anchor;
        ++run.opened;
    };
}
} // namespace

// Regression test for FRO1094: the picker was launched under the "+ Track" button while the Timeline was still
// collapsed, so it opened at the bottom of the window. It now anchors at the button's settled place.
TEST_F(FocusRegionMainComponentTest, AddTrackPickerAnchorsToTheButtonOfAnOpenedTimeline) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    mc.setSize(1600, 900);
    hideWelcomeScreen(mc);
    ASSERT_FALSE(mc.isBottomDockConfiguredVisible());

    AddTrackCommandRun run;
    armAddTrackHook(run);
    mc.getCommandManager().invokeDirectly(AppCommands::openAddTrackMenu, false);
    synth::ui::test_hooks::addTrackPickerHookForTest() = nullptr;

    ASSERT_EQ(run.opened, 1) << "animations off: the slide lands at once, so the picker opens in the same call";
    const auto button = mc.getTimelinePanel().getAddTrackButton().getScreenBounds();
    EXPECT_FALSE(button.isEmpty());
    EXPECT_EQ(run.anchor, button);
}

TEST_F(FocusRegionMainComponentTest, AddTrackPickerOpensAtOnceWhenTheTimelineIsAlreadyOpen) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    mc.setSize(1600, 900);
    hideWelcomeScreen(mc);
    mc.simulateToggleBottomPanelClick();
    ASSERT_TRUE(mc.isBottomDockConfiguredVisible());

    AddTrackCommandRun run;
    armAddTrackHook(run);
    mc.getCommandManager().invokeDirectly(AppCommands::openAddTrackMenu, false);
    synth::ui::test_hooks::addTrackPickerHookForTest() = nullptr;

    EXPECT_EQ(run.opened, 1);
    EXPECT_EQ(run.anchor, mc.getTimelinePanel().getAddTrackButton().getScreenBounds());
}

// A slide in flight (stood in for with a tween no VBlank drives) holds the picker back until the slide lands.
TEST_F(FocusRegionMainComponentTest, AddTrackPickerWaitsForTheTimelineSlideToLand) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    mc.setSize(1600, 900);
    hideWelcomeScreen(mc);
    mc.simulateToggleBottomPanelClick();
    mc.panelSlideForTest(synth::maincomponent::SlidingPanel::Timeline).snapTo(0.5f);
    mc.panelSlideForTest(synth::maincomponent::SlidingPanel::Timeline).retarget(1.0f, true);
    ASSERT_TRUE(mc.panelSlideForTest(synth::maincomponent::SlidingPanel::Timeline).isMoving());

    AddTrackCommandRun run;
    armAddTrackHook(run);
    mc.getCommandManager().invokeDirectly(AppCommands::openAddTrackMenu, false);
    EXPECT_EQ(run.opened, 0) << "still sliding: nothing to point at yet";

    mc.simulateToggleAiPanelClick(); // the next slide to land (headless: at once) ends this one too
    synth::ui::test_hooks::addTrackPickerHookForTest() = nullptr;
    EXPECT_EQ(run.opened, 1);
    EXPECT_EQ(run.anchor, mc.getTimelinePanel().getAddTrackButton().getScreenBounds());
}

TEST_F(FocusRegionMainComponentTest, AddTrackPickerIsDroppedWhenTheTimelineClosesBeforeTheSlideLands) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    mc.setSize(1600, 900);
    hideWelcomeScreen(mc);
    mc.simulateToggleBottomPanelClick();
    mc.panelSlideForTest(synth::maincomponent::SlidingPanel::Timeline).snapTo(0.5f);
    mc.panelSlideForTest(synth::maincomponent::SlidingPanel::Timeline).retarget(1.0f, true);

    AddTrackCommandRun run;
    armAddTrackHook(run);
    mc.getCommandManager().invokeDirectly(AppCommands::openAddTrackMenu, false);
    mc.simulateToggleBottomPanelClick(); // closed again before it landed
    synth::ui::test_hooks::addTrackPickerHookForTest() = nullptr;

    EXPECT_EQ(run.opened, 0);
    EXPECT_FALSE(mc.isBottomDockConfiguredVisible());
}

// A timeline hotkey's message ("Snap on") lands in MainComponent's toast, above the open timeline dock rather than
// behind it.
TEST_F(FocusRegionMainComponentTest, ATimelineHotkeyMessageShowsInTheToastOverTheOpenTimeline) {
    MainComponent mc(std::make_unique<FocusRegionMockProvider>());
    mc.setSize(1600, 900);
    hideWelcomeScreen(mc);
    mc.simulateToggleBottomPanelClick();
    ASSERT_TRUE(mc.isBottomDockConfiguredVisible());

    synth::ui::ToastComponent* toast = nullptr;
    for (auto* child : mc.getChildren())
        if (auto* candidate = dynamic_cast<synth::ui::ToastComponent*>(child))
            toast = candidate;
    ASSERT_NE(toast, nullptr);
    ASSERT_TRUE(static_cast<bool>(mc.getTimelinePanel().onShowMessage));

    mc.getTimelinePanel().onShowMessage("Follow: Smooth");
    EXPECT_TRUE(toast->isToastShown());
    EXPECT_EQ(toast->getMessageForTest(), "Follow: Smooth");
    const auto describe = [](const juce::Rectangle<int>& r) { return r.toString().toStdString(); };
    EXPECT_TRUE(mc.getBottomDock().getBounds().contains(toast->getBounds()))
        << "over the timeline, where the key was pressed; toast " << describe(toast->getBounds()) << " dock "
        << describe(mc.getBottomDock().getBounds()) << " dockVisible " << mc.getBottomDock().isVisible()
        << " timelineVisible " << mc.getTimelinePanel().isVisible() << " timelineInMc "
        << mc.isParentOf(&mc.getTimelinePanel()) << " timelineBounds " << describe(mc.getTimelinePanel().getBounds())
        << " activeTab " << (int)mc.getBottomDock().getActiveTab() << " slide "
        << mc.getPanelOpenProgressForTest(synth::maincomponent::SlidingPanel::Timeline);
    for (int i = mc.getIndexOfChildComponent(toast) + 1; i < mc.getNumChildComponents(); ++i)
        EXPECT_TRUE(mc.getChildComponent(i)->isAlwaysOnTop())
            << "only always-on-top siblings (the tooltip) may sit above";
    EXPECT_GT(mc.getIndexOfChildComponent(toast), mc.getIndexOfChildComponent(&mc.getBottomDock()))
        << "on top of the dock";

    mc.getTimelinePanel().onShowMessage("Snap on");
    EXPECT_EQ(toast->getMessageForTest(), "Snap on") << "a second change replaces the message";
}

// The guard of a ring that waits for a panel slide (the transport-bar key with the dock closed): a late ring must not
// steal focus a later scene or the user moved elsewhere.
TEST(DeferredRingStillWanted, DecidesFromTheSlideTheDockAndWhereTheKeysAre) {
    juce::Component panel, child, pressed, elsewhere;
    panel.addAndMakeVisible(child);
    using synth::ui::deferredRingStillWanted;
    EXPECT_TRUE(deferredRingStillWanted(false, true, &elsewhere, &pressed, panel)) << "nothing slid: ring now";
    EXPECT_FALSE(deferredRingStillWanted(true, false, &pressed, &pressed, panel)) << "dock closed again";
    EXPECT_FALSE(deferredRingStillWanted(true, true, &elsewhere, &pressed, panel)) << "keys moved elsewhere";
    EXPECT_FALSE(deferredRingStillWanted(true, true, nullptr, &pressed, panel)) << "focus left the window";
    EXPECT_TRUE(deferredRingStillWanted(true, true, &pressed, &pressed, panel)) << "keys unchanged";
    EXPECT_TRUE(deferredRingStillWanted(true, true, nullptr, nullptr, panel)) << "no focus then, none now";
    EXPECT_TRUE(deferredRingStillWanted(true, true, &child, &pressed, panel)) << "focus now inside the panel";
    EXPECT_TRUE(deferredRingStillWanted(true, true, &panel, &pressed, panel)) << "focus now on the panel";
}
