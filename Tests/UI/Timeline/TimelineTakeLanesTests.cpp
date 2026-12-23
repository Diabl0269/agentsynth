// TimelineTakeLanesTests.cpp: take lanes under an audio track (docs/timeline/take-comping.md) -- the Takes button and
// the lanes pushing the rows below them down, the swipe by the real mouse path and by keys, one undo step per swipe,
// the rebindable keys, the accessible names and a saved project that comes back with its takes. A real panel inside a
// MainComponent; an off-screen owner lands every fold at once, so positions are exact.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../MidiRemote/MidiRemoteMockProvider.h"
#include "AppUndoManager.h"
#include "MainComponent/MainComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TakeComp.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <cmath>
#include <gtest/gtest.h>

using synth::TrackId;

namespace {
// The default toggle chord differs per platform (Ctrl+L on Mac, Ctrl+Alt+L elsewhere).
juce::KeyPress takeToggleKey() {
    const auto mods = ShortcutManager::hostDefaultsPlatform() == ShortcutManager::DefaultsPlatform::Mac
                          ? juce::ModifierKeys(juce::ModifierKeys::ctrlModifier)
                          : juce::ModifierKeys(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier);
    return juce::KeyPress('l', mods, 0);
}

struct TakeRig {
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    synth::ui::TimelinePanelComponent* panel = nullptr;
    TrackId track;
    int setId = 0;

    explicit TakeRig(bool withTakes = true) {
        mc.setSize(1400, 900);
        mc.newPatchForTest();
        mc.simulateAddAudioTrackClick();
        mc.simulateAddAudioTrackClick();
        panel = &mc.getTimelinePanel();
        panel->setSize(1400, 700);
        // The panel restores its snap division from the saved user settings, which another test on the same machine
        // may have changed; the swipe ends are whole beats only on a whole-beat grid, so pin it.
        panel->getViewState().snap = synth::ui::TimelineViewState::Snap::Quarter;
        panel->getViewState().snapEnabled = true;
        track = doc().getTracks()[0].id;
        if (withTakes)
            addTakes();
    }
    void addTakes() {
        std::vector<synth::Take> takes;
        for (int i = 0; i < 4; ++i)
            takes.push_back({"Audio/take-" + juce::String(i + 1) + ".wav", 0.0, 0.0, 8.0, {}});
        setId = synth::addTakeSet(doc(), track, takes, 0.5);
    }
    synth::TimelineDoc& doc() { return mc.getTimelineDoc(); }
    const synth::TakeSet& set() { return doc().getTrack(track)->takeSets.at(0); }
    synth::ui::TimelineTakeLanes& lanes() { return panel->takeLanes(); }
    void open() {
        lanes().setExpanded(track, true);
        lanes().landFoldForTest();
    }
    // A press, a drag and a release on lane `take` from beat `a` to beat `b` through the lane's own mouse handlers.
    void swipeByMouse(int take, double a, double b) {
        auto* body = lanes().bodyFor(track, setId, take);
        ASSERT_NE(body, nullptr);
        const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
        // The panel's own beat-to-pixel mapping (its zoom can differ per platform), not a hard-coded 24 px a beat.
        const auto& view = panel->getViewState();
        const float xa = (float)juce::roundToInt(view.beatToX(a));
        const float xb = (float)juce::roundToInt(view.beatToX(b));
        body->mouseDown(makeTimelineMouseEvent(*body, {xa, 10.0f}, left, false, {xa, 10.0f}));
        body->mouseDrag(makeDragEvent(*body, {xb, 10.0f}, {xa, 10.0f}, left));
        body->mouseUp(makeDragEvent(*body, {xb, 10.0f}, {xa, 10.0f}, left));
    }
};

} // namespace

// Regression test for FRO2914: the take lanes used to sit under a 20 px "N takes" strip; now they start at the track's
// bottom edge and nothing is reserved while they are closed.
TEST(TimelineTakeLanesTests, TheLanesStartAtTheTrackEdgeAndPushTheRowsBelowDownAndFoldOpenAndShut) {
    TakeRig r(false);
    const int belowBefore = r.panel->getTrackHeaderAt(1)->getY();
    r.addTakes();
    using L = synth::ui::TimelineTakeLanes;
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore) << "closed lanes take no room: no summary row";
    EXPECT_EQ(r.lanes().blockHeight(r.track), 0);

    r.lanes().setExpanded(r.track, true);
    r.lanes().landFoldForTest();
    const auto* first = r.lanes().headerFor(r.track, r.setId, 0);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->getY(), r.panel->getTrackHeaderAt(0)->getBottom()) << "the first lane sits right under the row";
    EXPECT_EQ(r.lanes().bodyFor(r.track, r.setId, 0)->getY(),
              r.panel->getTrackHeaderAt(0)->getBottom() - (int)std::lround(r.panel->getViewState().trackScrollY));
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore + 4 * L::kRowHeight);
    r.lanes().setExpanded(r.track, false);
    r.lanes().landFoldForTest();
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore);
    EXPECT_FALSE(r.lanes().toggle(r.doc().getTracks()[1].id)) << "a track with no takes has nothing to show";
}

TEST(TimelineTakeLanesTests, ASwipeWithTheMousePicksTheTakeForThatRangeInOneUndoStep) {
    TakeRig r;
    r.open();
    ASSERT_EQ(r.set().comp.size(), 1u);
    EXPECT_EQ(r.set().comp[0].take, 3) << "the latest pass plays everywhere to begin with";
    const int clipsBefore = (int)r.doc().getTrack(r.track)->clips.size();

    r.swipeByMouse(1, 2.0, 4.0);
    ASSERT_EQ(r.set().comp.size(), 3u);
    EXPECT_EQ(r.set().comp[1], (synth::CompSegment{2.0, 4.0, 1}));
    EXPECT_EQ((int)r.doc().getTrack(r.track)->clips.size(), clipsBefore + 2) << "the stretch plays from its own clip";

    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.set().comp.size(), 1u) << "one undo step takes the whole swipe back";
    EXPECT_EQ((int)r.doc().getTrack(r.track)->clips.size(), clipsBefore);
    ASSERT_TRUE(r.mc.getUndoManager().redo());
    EXPECT_EQ(r.set().comp.size(), 3u);
}

TEST(TimelineTakeLanesTests, ADragThatDoesNotMoveSwipesNothing) {
    TakeRig r;
    r.open();
    auto* body = r.lanes().bodyFor(r.track, r.setId, 0);
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    body->mouseDown(makeTimelineMouseEvent(*body, {50.0f, 10.0f}, left, false, {50.0f, 10.0f}));
    body->mouseUp(makeClickEvent(*body, {50.0f, 10.0f}, left));
    EXPECT_EQ(r.set().comp.size(), 1u);
}

TEST(TimelineTakeLanesTests, TheKeysMoveABarRangeAndSwipeIt) {
    TakeRig r;
    r.open();
    auto* body = r.lanes().bodyFor(r.track, r.setId, 0);
    const auto key = [](int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); };
    EXPECT_TRUE(
        body->keyPressed(key(juce::KeyPress::rightKey))); // the bar under the playhead (beats 0 to 4), one bar on
    ASSERT_TRUE(body->pendingRange().has_value());
    EXPECT_DOUBLE_EQ(body->pendingRange()->first, 4.0);
    EXPECT_DOUBLE_EQ(body->pendingRange()->second, 8.0);
    EXPECT_TRUE(body->keyPressed(key(juce::KeyPress::leftKey)));
    EXPECT_TRUE(body->keyPressed(key(juce::KeyPress::returnKey)));
    EXPECT_EQ(synth::takeAtBeat(r.set(), 1.0), 0) << "bar one now plays take 1";
    EXPECT_EQ(synth::takeAtBeat(r.set(), 6.0), 3);
    EXPECT_TRUE(body->keyPressed(key(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(body->pendingRange().has_value());
}

TEST(TimelineTakeLanesTests, TheRebindableKeysShowTheLanesStepThroughThemAndSwipeTheBarAtThePlayhead) {
    TakeRig r;
    r.panel->focusTrackRow(r.track);
    const auto ctrlL = takeToggleKey();
    ASSERT_TRUE(r.panel->keyPressed(ctrlL));
    EXPECT_TRUE(r.lanes().isExpanded(r.track));
    EXPECT_TRUE(r.panel->keyPressed(ctrlL));
    EXPECT_FALSE(r.lanes().isExpanded(r.track));

    r.open();
    const auto commandAlt = juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier;
    r.lanes().bodyFor(r.track, r.setId, 1)->onFocused(); // the lane that took focus is the active one
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress(juce::KeyPress::returnKey, commandAlt, 0)));
    EXPECT_EQ(synth::takeAtBeat(r.set(), 1.0), 1) << "the bar under the playhead (beat 0) comes from take 2";
    EXPECT_EQ(synth::takeAtBeat(r.set(), 5.0), 3);
}

TEST(TimelineTakeLanesTests, KeepingTheCompositeDropsTheLanesAndLeavesTheClips) {
    TakeRig r;
    r.swipeByMouse(0, 0.0, 0.0); // no-op, lanes closed: keeps the rig honest about its first state
    r.open();
    r.swipeByMouse(1, 2.0, 4.0);
    const int clips = (int)r.doc().getTrack(r.track)->clips.size();
    ASSERT_TRUE(r.lanes().keepComposite(r.track));
    EXPECT_TRUE(r.doc().getTrack(r.track)->takeSets.empty());
    EXPECT_EQ((int)r.doc().getTrack(r.track)->clips.size(), clips);
    EXPECT_EQ(r.lanes().laneCount(r.track), 0);
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.doc().getTrack(r.track)->takeSets.size(), 1u);
}

TEST(TimelineTakeLanesTests, EveryCellHasAnAccessibleNameAndATooltip) {
    TakeRig r;
    r.open();
    auto* button =
        dynamic_cast<synth::ui::TrackTakesButton*>(r.panel->getTrackHeaderAt(0)->findChildWithID("trackTakesButton"));
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->getTitle().contains("4 takes")) << button->getTitle();
    EXPECT_TRUE(button->getTitle().startsWith("Hide takes")) << "open: the next press hides them";
    EXPECT_TRUE(button->getTooltip().isNotEmpty());
    for (int i = 0; i < 4; ++i) {
        auto* body = r.lanes().bodyFor(r.track, r.setId, i);
        auto* header = r.lanes().headerFor(r.track, r.setId, i);
        ASSERT_NE(body, nullptr);
        EXPECT_TRUE(body->getTitle().startsWith("Take " + juce::String(i + 1) + " of")) << body->getTitle();
        EXPECT_TRUE(body->getTooltip().isNotEmpty());
        EXPECT_NE(header->getTitle(), body->getTitle()) << "a scripted click finds the body by its own name";
        EXPECT_TRUE(body->getWantsKeyboardFocus());
    }
}

TEST(TimelineTakeLanesTests, AProjectLoadedWithTakesComesBackWithItsStripAndComp) {
    TakeRig r;
    r.swipeByMouse(0, 0.0, 0.0);
    r.open();
    r.swipeByMouse(2, 4.0, 8.0);
    const auto saved = r.doc().toVar();
    TakeRig fresh(false);
    ASSERT_TRUE(fresh.doc().fromVar(saved));
    ASSERT_EQ(fresh.doc().getTrack(r.track)->takeSets.size(), 1u);
    EXPECT_EQ(fresh.doc().getTrack(r.track)->takeSets[0].comp, r.doc().getTrack(r.track)->takeSets[0].comp);
    auto* button = fresh.panel->getTrackHeaderAt(0)->findChildWithID("trackTakesButton");
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->isVisible()) << "the Takes button shows on load";
    EXPECT_EQ(fresh.panel->getTrackHeaderAt(1)->getY(),
              fresh.panel->getTrackHeaderAt(0)->getY() + fresh.panel->getTrackHeaderAt(0)->getHeight())
        << "closed lanes reserve nothing";
}
