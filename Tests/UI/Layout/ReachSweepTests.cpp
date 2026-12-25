// ReachSweepTests.cpp -- real keys reach every stop of every keyboard focus region, and every stop they land on shows
// that it has focus. A real MainComponent is put on the desktop and keys are delivered the way the operating system
// does (RealKeyDelivery.h: the window's peer, never a component's keyPressed). Each scene below (every main view with
// the dock open, the canvas with it closed, the library showing Sounds with a sound selected, the timeline's side pane,
// a piano roll, a drum machine, the mixer's side pane, the AI panel with the Mod Matrix, the AI panel holding an edit
// plan card) is walked region by region (ReachSweepWalk.h: Down, Up, Left, Right, Tab, Shift+Tab and Escape from every
// place focus lands, the toolbars' and panels' key rings walked to their end, then the global keys Cmd+1..4 and
// Cmd+Shift+Up each followed by the arrows).
//
// After every key it asserts that focus is in some region, that the stop it landed on draws a ring (or a ring source of
// its region shows), that no ring stays on after focus left its owner, and that Tab leaves a region for the next open
// one; after the walk, that every stop of the region was reached by keys. A failure prints
// "<scene> / <region id> / <control>: <what>" (the key and the previous stop are printed beside it, not in it); a
// control is named by its class and title, button text or component id, with digits written as '#'. A gap that is known
// and ticketed lives in kKnownGaps; the list may only shrink (docs/development/accessibility.md).
// AGENTSYNTH_REACH_VERBOSE=1 prints every step.
#include "../../TestSettingsHelpers.h"
#include "KeyboardSweepShell.h"
#include "MainComponent/ToastHost.h"
#include "ReachSweepPress.h"
#include "ReachSweepWalk.h"
#include "UI/Library/LibrarySidebarViews.h"
#include "UI/Timeline/TimelinePanelComponent/ClipEditorReach.h"
#include <gtest/gtest.h>

using namespace synth::test::keyboard_sweep;
using namespace synth::test::real_keys;
using Tab = synth::ui::BottomDockComponent::Tab;
using synth::ui::SidebarView;

namespace {

// A gap that is known and has a ticket. Key: "<scene> / <region id> / <control>: <what>" as a finding prints it.
const std::vector<KnownGap> kKnownGaps = {
    // The drum machine's rows and lane chips are not on its Tab walk: the grid's own keys reach a row.
    {"drum machine open / timeline / LaneChipRow 'Lanes': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Clap row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Closed hat row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Cowbell row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Cymbal row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Kick row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Open hat row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Snare row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / NameButton 'Tom row': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Clap': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Closed hat': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Cowbell': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Cymbal': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Kick': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Open hat': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Snare': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Mute Tom': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Clap': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Closed hat': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Cowbell': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Cymbal': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Kick': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Open hat': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Snare': not reached by keys", "FRO1549"},
    {"drum machine open / timeline / TextButton 'Solo Tom': not reached by keys", "FRO1549"},
    // Seen on the CI runner only, so marked `varies`: its smaller screen changes the piano roll's layout and the
    // timing of the mixer's column fade and the dock's closing.
    {"piano roll open / timeline / TimelineClipLaneArea 'Clips': not reached by keys", "FRO1818", true},
    // Cmd+1 with the dock closed opens it and lands on its tab strip while the pane is still sliding in; the walk waits
    // for the strip to get a size, and on a slow runner the slide may still not have started.
    {"canvas, dock closed / dockTabs / TabStripFocus 'Panel tabs': lands on a stop that draws no ring", "FRO1819",
     true},
};

class FocusHelper : public juce::Component {
public:
    FocusHelper() {
        setWantsKeyboardFocus(true);
        setInterceptsMouseClicks(false, false);
    }
};

struct Scene {
    const char* name;
    std::function<void()> setup;
};

class ReachSweepShell : public KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (mc_ == nullptr)
            return;
        mc_->addAndMakeVisible(helper_);
        helper_.setBounds(0, 0, 4, 4);
    }
    void TearDown() override {
        if (mc_ != nullptr)
            mc_->removeChildComponent(&helper_);
        KeyboardDesktopShell::TearDown();
    }

    struct Layout {
        Tab view = Tab::Canvas;
        bool dockOpen = true;
        bool timelineSidePane = false;
        bool mixerSidePane = false;
        SidebarView library = SidebarView::Modules;
    };

    synth::ClipId clip() {
        if (!clip_.has_value())
            clip_ = mc_->getTimelineDoc().addClip(mc_->getTimelineDoc().getTracks().front().id, 0.0, 8.0, "Clip");
        return *clip_;
    }

    void showDock(bool open) {
        if (open && !mc_->isBottomDockConfiguredVisible())
            mc_->ensureBottomDockOpen();
        if (!open && mc_->isBottomDockConfiguredVisible())
            mc_->toggleBottomPanelFromShortcut();
    }

    void selectFirstSound(synth::ui::SoundBrowserComponent& sounds) {
        // Walk down from the first place or folder until a sound row shows.
        for (int depth = 0; depth < 5; ++depth) {
            synth::test::waitUntil([&] { return !sounds.getRows().empty(); }, 2000, 20);
            const auto& rows = sounds.getRows();
            for (size_t i = 0; i < rows.size(); ++i)
                if (rows[i].kind == synth::ui::SoundBrowserComponent::RowKind::Sound) {
                    sounds.selectRow((int)i);
                    return;
                }
            const synth::ui::SoundBrowserComponent::Row* next = nullptr;
            for (const auto& row : rows)
                if (next == nullptr && (row.kind == synth::ui::SoundBrowserComponent::RowKind::Place ||
                                        row.kind == synth::ui::SoundBrowserComponent::RowKind::Folder))
                    next = &row;
            if (next == nullptr)
                return;
            const auto place = next->placeId.isNotEmpty() ? next->placeId : sounds.getPlaceId();
            const auto folder = next->folder;
            sounds.showLocation(place, folder);
            sounds.completeListAnimationForTest();
        }
    }

    void showSounds(bool shown) {
        auto& lib = mc_->getLibrarySidebarForTest();
        lib.setView(shown ? SidebarView::Sounds : SidebarView::Modules, false);
        lib.completeViewMotionForTest();
        mc_->resized();
        if (shown) {
            selectFirstSound(lib.getSounds());
            mc_->resized();
        }
    }

    void arrange(const Layout& l) {
        // A scene starts with the Mod Matrix closed (the last scene, or a key in it, may have opened it): a matrix left
        // toggled on while the canvas is hidden is not on screen and cannot take focus.
        if (mc_->getGraphEditor().isModMatrixVisible()) {
            mc_->simulateToggleModMatrixClick();
            mc_->getGraphEditor().completeModMatrixSlideForTest();
        }
        auto& timeline = mc_->getTimelinePanel();
        timeline.closePianoRoll();
        timeline.closeDrumMachine();
        const auto track = mc_->getTimelineDoc().getTracks().front().id;
        timeline.selectTracks({track}, track);
        clip(); // a track holding a clip, so Tab from its row has the clip lane to enter
        mc_->setMainViewForTest(l.view);
        showDock(l.dockOpen);
        if (l.dockOpen) // a fixed dock tab, so a key that switched it is put back
            mc_->showBottomDockTab(l.view == Tab::Timeline ? Tab::Canvas : Tab::Timeline);
        if (timeline.getSidePane().isOpen() != l.timelineSidePane)
            timeline.toggleSidePane(l.timelineSidePane);
        synth::test::reach::setMixerSidePaneOpen(*mc_, l.mixerSidePane);
        showSounds(l.library == SidebarView::Sounds);
        mc_->resized();
    }

    std::vector<Scene> scenes() {
        std::vector<Scene> all;
        for (const auto& [name, view] : {std::pair{"canvas", Tab::Canvas}, std::pair{"timeline", Tab::Timeline},
                                         std::pair{"mixer", Tab::Mixer}, std::pair{"midiRemote", Tab::MidiRemote}})
            all.push_back({name, [this, view = view] { arrange({view}); }});
        all.push_back({"canvas, dock closed", [this] { arrange({Tab::Canvas, false}); }});
        all.push_back({"library sounds", [this] { arrange({Tab::Canvas, true, false, false, SidebarView::Sounds}); }});
        all.push_back({"timeline side pane", [this] { arrange({Tab::Timeline, true, true}); }});
        all.push_back({"piano roll open", [this] {
                           arrange({Tab::Timeline});
                           mc_->getTimelinePanel().openPianoRoll(clip());
                           // Open the panel only if shut, and land its slide so the walk starts from the settled
                           // layout.
                           auto& roll = mc_->getTimelinePanel().getPianoRoll();
                           if (!roll.isScalePanelShowing())
                               roll.toggleScalePanel();
                           roll.setScalePanelOpenProgressForTest(1.0f);
                           mc_->resized();
                       }});
        all.push_back({"drum machine open", [this] {
                           arrange({Tab::Timeline});
                           mc_->getTimelinePanel().openDrumMachine(clip());
                           mc_->resized();
                       }});
        all.push_back({"mixer side pane", [this] { arrange({Tab::Mixer, true, false, true}); }});
        all.push_back({"canvas, AI panel and Mod Matrix", [this] {
                           arrange({Tab::Canvas});
                           for (const char* id : {"aiPanel", "modMatrix"}) {
                               const auto* region = mc_->getFocusRegionsForTest().findById(id);
                               if (region != nullptr && !region->isCurrentlyOpen()) {
                                   if (region->open)
                                       region->open();
                                   else
                                       mc_->simulateToggleModMatrixClick();
                               }
                           }
                           mc_->resized();
                       }});
        // Last: the answer stays in the chat for whatever scene follows.
        all.push_back({"AI panel with a plan card", [this] {
                           arrange({Tab::Canvas});
                           if (const auto* region = mc_->getFocusRegionsForTest().findById("aiPanel");
                               region != nullptr && !region->isCurrentlyOpen())
                               region->open();
                           if (!planCardShown_) {
                               mc_->getAiChatComponent().showAssistantAnswerForTesting(
                                   R"({"nodes":[{"id":1,"type":"Oscillator"},{"id":2,"type":"Audio Output"}],)"
                                   R"("connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0}]})");
                               planCardShown_ = true;
                           }
                           mc_->resized();
                       }});
        return all;
    }

    // The Sounds preview strip's Tab order in a scene: Tab from the list lands on the strip's first control, Tab from
    // any strip control leaves the sidebar for the region after it in the cycle (the one beside it on screen, never
    // the window's top toolbar), and Shift+Tab from a strip control comes back to the list.
    void checkPreviewStripTab(const Scene& scene) {
        scene.setup();
        showSounds(true);
        auto& sounds = mc_->getLibrarySidebarForTest().getSounds();
        auto& strip = sounds.getPreviewFooter();
        const auto stops = synth::ui::shownFocusableDescendants(strip);
        const auto& registry = mc_->getFocusRegionsForTest();
        ASSERT_TRUE(strip.isShowing() && !stops.empty()) << scene.name << ": the preview strip shows no control";
        const auto expected = registry.nextOpenRegionId("library", true);
        ASSERT_NE(expected, juce::String("toolbar")) << scene.name;
        for (auto* stop : stops) {
            juce::Component::SafePointer<juce::Component> control(stop);
            ASSERT_TRUE(takeFocus(*control)) << scene.name << " / " << describe(*control);
            const auto name = describe(*control);
            deliver(*control, kTabKey());
            const auto* landed = registry.regionContaining(juce::Component::getCurrentlyFocusedComponent());
            EXPECT_TRUE(landed != nullptr && landed->id == expected)
                << scene.name << ": Tab from the preview strip's " << name << " lands in "
                << (landed != nullptr ? landed->id.toStdString() : std::string("no region")) << ", not "
                << expected.toStdString();
            if (control == nullptr || !takeFocus(*control))
                continue;
            deliver(*control, kShiftTabKey());
            auto* back = juce::Component::getCurrentlyFocusedComponent();
            EXPECT_TRUE(back == &sounds || (back != nullptr && sounds.isParentOf(back) && !strip.isParentOf(back)))
                << scene.name << ": Shift+Tab from the preview strip's " << name << " does not return to the list";
        }
        sounds.focusList();
        synth::test::flushMessageQueue();
        if (auto* list = juce::Component::getCurrentlyFocusedComponent()) {
            deliver(*list, kTabKey());
            EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), stops.front())
                << scene.name << ": Tab from the Sounds list does not land on the preview strip's first control";
        }
    }

    static const juce::KeyPress& kShiftTabKey() {
        static const juce::KeyPress key(juce::KeyPress::tabKey, juce::ModifierKeys::shiftModifier, 0);
        return key;
    }

    static const juce::KeyPress& kTabKey() {
        static const juce::KeyPress key(juce::KeyPress::tabKey);
        return key;
    }

    FocusHelper helper_;
    std::optional<synth::ClipId> clip_;
    bool planCardShown_ = false;
};

class ReachSweepFindings : public SweepFindings {
public:
    ReachSweepFindings()
        : SweepFindings("reach", kKnownGaps) {}
};

} // namespace

TEST_F(ReachSweepShell, RealKeysReachEveryStopOfEveryRegionAndEachLandingShowsItsFocus) {
#if !JUCE_MAC
    GTEST_SKIP() << "the known-gap list is measured on macOS; fonts, audio devices and menus differ on other platforms";
#endif
    ReachSweepFindings findings;
    for (const auto& scene : scenes()) {
        scene.setup();
        synth::test::flushMessageQueue();
        synth::test::reach::ReachWalker walker(*mc_, helper_, findings, scene.name, scene.setup);
        walker.walkAll();
    }
    findings.expectOnlyKnownGaps();
}

// Regression test for FRO2151: a mouse press on a control left a focus ring on what took the keys. In every scene a
// real press on the controls of every open region shows no ring, and the next key shows it (ReachSweepPress.h). A
// region added to the registry that no scene opens and presses fails here, and so does one where no press puts the
// keys on something ringed, unless a click never gives that region the keys (kClickNeverGivesKeys, which only shrinks).
TEST_F(ReachSweepShell, APressShowsNoFocusRingInAnyRegionAndTheNextKeyBringsIt) {
    const synth::test::reach::IgnoreWindowOrder ignoreWindowOrder;
    const synth::test::reach::MotionOff motionOff;
    static const std::vector<KnownGap> kNoGaps;
    SweepFindings findings("press", kNoGaps);
    static const std::map<std::string, std::string> kClickNeverGivesKeys{
        {"toolbar", "its buttons take no keyboard focus: the bar is one stop with a roving ring"},
        {"dockTabs", "a pressed tab hands the keys to the view it opens"},
        {"timelineRouting", "its controls leave the keys with the timeline"},
    };
    synth::test::reach::PressWalker::Coverage covered;
    auto all = scenes();
    all.push_back({"undo history", [this] {
                       arrange({Tab::Canvas});
                       if (const auto* region = mc_->getFocusRegionsForTest().findById("undoHistory");
                           region != nullptr && !region->isCurrentlyOpen())
                           region->open();
                       mc_->resized();
                   }});
    for (const auto& scene : all) {
        scene.setup();
        synth::test::flushMessageQueue();
        synth::test::reach::PressWalker(*mc_, helper_, findings, scene.name, scene.setup).pressAll(covered);
    }
    findings.expectOnlyKnownGaps();
    for (const auto& region : mc_->getFocusRegionsForTest().getRegions()) {
        const auto id = region.id.toStdString();
        EXPECT_TRUE(covered.pressed.count(id) > 0) << "no scene pressed a control of region " << id;
        const auto listed = kClickNeverGivesKeys.find(id);
        if (listed == kClickNeverGivesKeys.end())
            EXPECT_TRUE(covered.judged.count(id) > 0)
                << "no press in region " << id << " put the keys on something that shows a ring";
        else
            EXPECT_EQ(covered.judged.count(id), 0u)
                << "a click now gives region " << id << " the keys, take it off the list (" << listed->second << ")";
    }
}

// A scene with an action toast showing, on both toast surfaces: real Tab from each open region's root (and Shift+Tab)
// puts focus on the toast's button, Escape dismisses the toast and gives the keys back to the region, Return presses
// the button once and gives them back too, and Tab from the button goes on to the region after the one it left.
TEST_F(ReachSweepShell, ATabWhileAnActionToastShowsLandsOnItsButtonFromEveryRegionOfEveryScene) {
#if !JUCE_MAC
    GTEST_SKIP() << "measured on macOS with the other sweeps";
#endif
    auto& host = mc_->getToastHostForTest();
    auto& toast = host.view();
    auto& registry = mc_->getFocusRegionsForTest();
    int pressed = 0;
    const auto show = [&](synth::ToastSurface surface) {
        toast.dismissNow();
        host.show(surface, "Loop on", "Show timeline", [&pressed] { ++pressed; }, "Open the timeline");
        toast.finishMotionForTest();
    };
    int checked = 0;
    for (const auto& scene : scenes()) {
        scene.setup();
        synth::test::flushMessageQueue();
        for (const auto surface : {synth::ToastSurface::canvas, synth::ToastSurface::timeline}) {
            for (const auto* region : registry.openRegions()) {
                juce::Component::SafePointer<juce::Component> root(region->root);
                const std::string where = std::string(scene.name) + " / " + region->id.toStdString() + " / " +
                                          (surface == synth::ToastSurface::canvas ? "canvas" : "timeline") + " toast";
                show(surface);
                if (root == nullptr || !takeFocus(*root))
                    continue;
                ++checked;
                // A region that walks its own stops with Tab (a clip editor, a ringed bar) hands Tab on at its end:
                // press until the button has the keys, from wherever focus is, and name where the entering press was.
                const auto enter = [&](const juce::KeyPress& key) -> juce::Component::SafePointer<juce::Component> {
                    for (int presses = 0; presses < 80; ++presses) {
                        juce::Component::SafePointer<juce::Component> before(
                            juce::Component::getCurrentlyFocusedComponent());
                        if (before == nullptr)
                            return nullptr;
                        deliver(*before, key);
                        if (toast.getActionButton().hasKeyboardFocus(false))
                            return before;
                    }
                    return nullptr;
                };
                const auto origin = enter(kTabKey());
                ASSERT_TRUE(origin != nullptr) << where << ": Tab never reaches the button";
                EXPECT_TRUE(toast.isToastShown()) << where;

                // Tab from the button leaves for the region after the one it came from; the toast stays up.
                const auto* from = registry.regionContaining(origin.getComponent());
                deliver(toast.getActionButton(), kTabKey());
                const auto* landed = registry.regionContaining(juce::Component::getCurrentlyFocusedComponent());
                EXPECT_TRUE(from != nullptr && landed != nullptr &&
                            landed->id == registry.nextOpenRegionId(from->id, true))
                    << where << ": Tab from the button lands in "
                    << (landed != nullptr ? landed->id.toStdString() : std::string("no region"));

                // Shift+Tab enters it as well; Escape dismisses it and the keys go back to where they were.
                if (!takeFocus(*root))
                    continue;
                const auto shiftOrigin = enter(kShiftTabKey());
                ASSERT_TRUE(shiftOrigin != nullptr) << where << ": Shift+Tab never reaches the button";
                deliver(toast.getActionButton(), kEscape);
                EXPECT_FALSE(toast.isToastShown()) << where << ": Escape leaves the toast up";
                EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), shiftOrigin.getComponent())
                    << where << ": Escape does not give the keys back";

                // Return presses the button once, and the keys go back too.
                show(surface);
                if (!takeFocus(*root))
                    continue;
                pressed = 0;
                const auto pressOrigin = enter(kTabKey());
                ASSERT_TRUE(pressOrigin != nullptr) << where;
                deliver(toast.getActionButton(), kReturn);
                EXPECT_EQ(pressed, 1) << where << ": Return does not press the button once";
                EXPECT_FALSE(toast.isToastShown()) << where;
                EXPECT_EQ(juce::Component::getCurrentlyFocusedComponent(), pressOrigin.getComponent()) << where;
            }
        }
    }
    toast.dismissNow();
    EXPECT_GT(checked, 0);
}

// Tab after the Sounds preview strip goes on to the region beside the sidebar in every main view, and comes back.
TEST_F(ReachSweepShell, TabFromThePreviewStripLeavesForTheRegionBesideTheSidebarAndShiftTabComesBack) {
#if !JUCE_MAC
    GTEST_SKIP() << "measured on macOS with the other sweeps";
#endif
    for (const auto& scene : scenes())
        checkPreviewStripTab(scene);
}

// Each clip editor's header answers the arrow keys on real key delivery: Tab from the grid lands on the first stop,
// Right (Alt+Right on a stop that keeps the plain arrows) moves to the next stop and Left comes back, and Left past
// the first stop returns to the grid.
TEST_F(ReachSweepShell, TheHeaderOfEachOpenClipEditorStepsAlongItsStopsWithLeftAndRightOnRealKeys) {
#if !JUCE_MAC
    GTEST_SKIP() << "real key delivery is measured on macOS with the other sweeps";
#endif
    const auto plain = [](int code) { return juce::KeyPress(code, juce::ModifierKeys(), 0); };
    const auto alt = [](int code) {
        return juce::KeyPress(code, juce::ModifierKeys(juce::ModifierKeys::altModifier), 0);
    };
    const auto focused = [] { return juce::Component::getCurrentlyFocusedComponent(); };
    // A button takes the plain arrow; any other stop may keep the plain arrows for itself (the View switch would change
    // its mode), so it takes the Alt chord.
    const auto step = [&](int code) {
        auto* before = focused();
        if (before == nullptr)
            return false;
        deliver(*before, dynamic_cast<juce::Button*>(before) != nullptr ? plain(code) : alt(code));
        return focused() != before;
    };
    for (const auto& scene : scenes()) {
        const juce::String name(scene.name);
        if (name != "piano roll open" && name != "drum machine open")
            continue;
        scene.setup();
        auto* grid = synth::ui::openClipEditorGrid(mc_->getTimelinePanel());
        ASSERT_NE(grid, nullptr) << scene.name;
        ASSERT_EQ(name == "piano roll open", grid == &mc_->getTimelinePanel().getPianoRoll())
            << scene.name << ": the open editor is " << describe(*grid);
        ASSERT_TRUE(takeFocus(*grid)) << scene.name;
        deliver(*grid, kTabKey());
        auto* first = focused();
        ASSERT_TRUE(first != nullptr && first != grid) << scene.name << ": Tab from the grid stays on the grid";
        ASSERT_TRUE(step(juce::KeyPress::rightKey))
            << scene.name << ": Right does not leave " << describe(*first) << " (grid " << describe(*grid) << ")";
        auto* second = focused();
        EXPECT_TRUE(second != grid && second != first) << scene.name << ": Right does not reach the next stop";
        ASSERT_TRUE(step(juce::KeyPress::leftKey))
            << scene.name << ": Left does not leave " << describe(*second) << " (first " << describe(*first)
            << ", grid " << describe(*grid) << ")";
        EXPECT_EQ(focused(), first) << scene.name << ": Left does not come back to the first stop";
        ASSERT_TRUE(step(juce::KeyPress::leftKey)) << scene.name << ": Left from the first stop does not leave it";
        EXPECT_EQ(focused(), grid) << scene.name << ": Left past the first stop does not return to the grid";
    }
}

// The library column, in every scene and both views: Tab's landing is the root, then real Down keys step switch ->
// search -> list (Sounds: the list takes focus and selects a row; Modules: the cursor lands on the first row, focus
// stays in the field), and Up keys walk back to the switch and the root.
TEST_F(ReachSweepShell, TheLibraryColumnStepsRootSwitchSearchListWithRealKeysInBothViews) {
#if !JUCE_MAC
    GTEST_SKIP() << "measured on macOS with the other sweeps";
#endif
    const auto press = [this](const juce::KeyPress& key) {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        return focused != nullptr && deliver(*focused, key).handled;
    };
    const juce::KeyPress down(juce::KeyPress::downKey, juce::ModifierKeys(), 0);
    const juce::KeyPress up(juce::KeyPress::upKey, juce::ModifierKeys(), 0);
    for (const auto& scene : scenes()) {
        for (const auto view : {SidebarView::Sounds, SidebarView::Modules}) {
            scene.setup();
            showSounds(view == SidebarView::Sounds);
            auto& lib = mc_->getLibrarySidebarForTest();
            const auto focused = []() { return juce::Component::getCurrentlyFocusedComponent(); };
            const std::string where =
                std::string(scene.name) + ", " + (view == SidebarView::Sounds ? "Sounds" : "Modules");
            ASSERT_TRUE(mc_->getFocusRegionsForTest().focusRegionById("library")) << where;
            ASSERT_TRUE(synth::test::waitUntil([&] { return lib.hasKeyboardFocus(false); }, 1000, 20))
                << where << ": the region cycle does not leave focus on the column's root";

            ASSERT_TRUE(press(down)) << where;
            EXPECT_EQ(focused(), &lib.getSwitch()) << where << ": Down from the root";
            ASSERT_TRUE(press(down)) << where;
            auto* search = focused();
            ASSERT_NE(search, nullptr);
            EXPECT_EQ(search->getTitle(), view == SidebarView::Sounds ? "Search sounds" : "Search library")
                << where << ": Down from the switch";
            ASSERT_TRUE(press(down)) << where;
            if (view == SidebarView::Sounds)
                EXPECT_EQ(focused(), &lib.getSounds().getFiltersButton())
                    << where << ": Down from the Sounds search steps to Filters";
            else
                EXPECT_EQ(focused(), search) << where << ": the Modules list is a cursor kept in the search field";

            // Up retraces Down: Up from Filters returns to the search field.
            if (view == SidebarView::Sounds) {
                ASSERT_TRUE(press(up)) << where;
                EXPECT_EQ(focused(), search) << where << ": Up from Filters returns to the search";
                ASSERT_TRUE(press(juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys(), 0))) << where;
                ASSERT_EQ(focused(), &lib.getSounds()) << where << ": Return in the search enters the list";
                ASSERT_TRUE(press(juce::KeyPress(juce::KeyPress::escapeKey, juce::ModifierKeys(), 0))) << where;
                EXPECT_EQ(focused(), &lib) << where << ": Escape from the list returns to the root";
                ASSERT_TRUE(press(down));
                ASSERT_TRUE(press(down));
            } else {
                // The cursor may sit on a later row (it is kept between visits): Up walks it to the first, then leaves.
                for (int i = 0; i < 80 && focused() != &lib.getSwitch(); ++i)
                    ASSERT_TRUE(press(up)) << where;
                EXPECT_EQ(focused(), &lib.getSwitch()) << where << ": Up from the first Modules row";
                ASSERT_TRUE(press(down));
            }
            for (int i = 0; i < 80 && focused() != &lib.getSwitch(); ++i)
                ASSERT_TRUE(press(up)) << where;
            EXPECT_EQ(focused(), &lib.getSwitch()) << where << ": Up from the search";
            ASSERT_TRUE(press(up)) << where;
            EXPECT_EQ(focused(), &lib) << where << ": Up from the switch";
        }
    }
}

// Regression test for FRO1530: a strip clicked, then Cmd+1 (the timeline tab, which takes the keys onto the tab strip)
// and Right (back to the Mixer tab) showed the strip's ring while no key acted on it.
TEST_F(ReachSweepShell, ARingedMixerStripLosesItsRingWhenAnotherTabTakesTheKeysAndTheMixerComesBack) {
    const auto view = [this] { return synth::test::reach::mixerFocusView(*mc_); };
    const auto press = [this](const juce::KeyPress& key) {
        auto* focused = juce::Component::getCurrentlyFocusedComponent();
        return deliver(focused != nullptr ? *focused : *mc_, key).handled;
    };
    const juce::KeyPress right(juce::KeyPress::rightKey, juce::ModifierKeys(), 0);
    const juce::KeyPress cmd1('1', juce::ModifierKeys(juce::ModifierKeys::commandModifier), 0);

    mc_->setMainViewForTest(Tab::Canvas);
    mc_->ensureBottomDockOpen();
    mc_->getBottomDock().setActiveTab(Tab::Mixer);
    mc_->resized();
    ASSERT_TRUE(synth::test::waitUntil([&] { return view().visible; }, 2000));
    ASSERT_TRUE(takeFocus(*view().panel)) << "this machine would not give a temporary window the keyboard";
    ASSERT_TRUE(press(right));
    ASSERT_EQ(view().focusedColumn, 0);
    ASSERT_EQ(view().stripsRinging, 1);

    ASSERT_TRUE(press(cmd1)); // the Timeline tab; the keys go to the tab strip
    ASSERT_TRUE(synth::test::waitUntil([&] { return !view().visible; }, 2000));
    ASSERT_TRUE(press(right)); // the tab strip's Right: the Mixer tab again
    ASSERT_TRUE(synth::test::waitUntil([&] { return view().visible; }, 2000));
    synth::test::flushMessageQueue();

    EXPECT_FALSE(view().holdsKeys) << "the keys are on the tab strip, not the mixer";
    EXPECT_EQ(view().stripsRinging, 0) << "no strip may show a ring the keys do not act on";
    EXPECT_FALSE(view().outlineShown);

    // A click or Tab into the mixer makes the ring honest again.
    ASSERT_TRUE(takeFocus(*view().panel));
    synth::test::flushMessageQueue();
    EXPECT_EQ(view().stripsRinging, 1);
}
