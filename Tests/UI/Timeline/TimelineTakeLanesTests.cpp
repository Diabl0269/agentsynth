// TimelineTakeLanesTests.cpp: take lanes under an audio track (docs/timeline/take-comping.md) -- the Takes button and
// the lanes pushing the rows below them down, the Range tool swipe by the real mouse path and by keys, one undo step
// per swipe, the rebindable keys, the accessible names, the reorder drop and a saved project that comes back with its
// takes. A real panel inside a
// MainComponent; an off-screen owner lands every fold at once, so positions are exact.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../Layout/ReorderDragPreviewCommit.h"
#include "../MidiRemote/MidiRemoteMockProvider.h"
#include "AppUndoManager.h"
#include "MainComponent/MainComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/TakeComp.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TakeLanes/TakeLaneParts.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include "UI/Timeline/TrackTakesButton.h"
#include <cmath>
#include <gtest/gtest.h>
#include <optional>
#include <vector>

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
        EXPECT_TRUE(synth::addTakes(doc(), track, takes, {0.5}));
    }
    synth::TimelineDoc& doc() { return mc.getTimelineDoc(); }
    // Looked up every time: edits and undo move the doc's tracks and lanes.
    const synth::Track& vox() { return *doc().getTrack(track); }
    synth::TakeLaneId laneId(int lane) { return vox().takeLanes.at((size_t)lane).id; }
    synth::ClipRow row(int lane) { return {track, laneId(lane)}; }
    synth::ui::TimelineTakeLanes& lanes() { return panel->takeLanes(); }
    synth::ui::TakeHeader* header(int lane) { return lanes().headerFor(row(lane)); }
    synth::ui::TimelineClipLaneArea& clips() { return panel->getClipLaneArea(); }
    void open() {
        lanes().setExpanded(track, true);
        lanes().landMotionForTest();
    }
    void useRangeTool() { panel->setActiveTool(synth::ui::EditTool::Range); }
    // A press, a drag and a release with the Range tool on lane `lane` from beat `a` to beat `b`, through the clip
    // lane area's own mouse handlers.
    void swipeByMouse(int lane, double a, double b) {
        useRangeTool();
        auto& area = clips();
        const auto layout = area.getRowLayout();
        const synth::ui::RowRef ref{0, lane};
        ASSERT_GT(layout.rowHeight(ref), 0);
        // The panel's own beat-to-pixel mapping (its zoom can differ per platform), not a hard-coded 24 px a beat.
        const auto& view = panel->getViewState();
        const float xa = (float)juce::roundToInt(view.beatToX(a));
        const float xb = (float)juce::roundToInt(view.beatToX(b));
        const float y = (float)(layout.rowTop(ref) + layout.rowHeight(ref) / 2 - (int)std::llround(view.trackScrollY));
        const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
        area.mouseDown(makeTimelineMouseEvent(area, {xa, y}, left, false, {xa, y}));
        area.mouseDrag(makeDragEvent(area, {xb, y}, {xa, y}, left));
        area.mouseUp(makeDragEvent(area, {xb, y}, {xa, y}, left));
    }
};

// The file the track plays at `beat` (read well away from a seam, where two pieces overlap).
juce::String playedAt(TakeRig& r, double beat) {
    for (const auto& clip : synth::clipsAsPlayed(r.vox()))
        if (beat > clip.startBeat && beat < clip.startBeat + clip.lengthBeats)
            return clip.assetRef;
    return {};
}

juce::String takeFile(int take) { return "Audio/take-" + juce::String(take) + ".wav"; }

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

    r.open();
    const auto* first = r.header(0);
    ASSERT_NE(first, nullptr);
    EXPECT_EQ(first->getY(), r.panel->getTrackHeaderAt(0)->getBottom()) << "the first lane sits right under the row";
    EXPECT_EQ(r.clips().getRowLayout().rowTop({0, 0}), r.panel->getTrackHeaderAt(0)->getBottom())
        << "the lane's clip row starts where its header does";
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore + 5 * L::kRowHeight) << "four takes and the empty lane";
    r.lanes().setExpanded(r.track, false);
    r.lanes().landMotionForTest();
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), belowBefore);
    const auto midi = r.doc().addTrack(synth::TrackKind::Midi, "Keys");
    EXPECT_FALSE(r.lanes().toggle(midi)) << "only an audio track has take lanes";
}

TEST(TimelineTakeLanesTests, AnAudioTrackWithNoTakesOpensOntoTheEmptyLane) {
    TakeRig r(false);
    const int below = r.panel->getTrackHeaderAt(1)->getY();
    ASSERT_TRUE(r.lanes().toggle(r.track));
    r.lanes().landMotionForTest();
    EXPECT_EQ(r.panel->getTrackHeaderAt(1)->getY(), below + synth::ui::TimelineTakeLanes::kRowHeight);
    auto* empty = r.lanes().headerFor(synth::ClipRow::newLaneOf(r.track));
    ASSERT_NE(empty, nullptr);
    EXPECT_TRUE(empty->getTitle().startsWith("Empty lane of")) << empty->getTitle();
    EXPECT_FALSE(empty->soloButton().isVisible()) << "there is nothing to solo";
}

TEST(TimelineTakeLanesTests, ASwipeWithTheMousePicksTheTakeForThatRangeInOneUndoStep) {
    TakeRig r;
    r.open();
    ASSERT_EQ(r.vox().clips.size(), 1u);
    EXPECT_EQ(playedAt(r, 3.0), takeFile(4)) << "the latest pass plays everywhere to begin with";

    r.swipeByMouse(1, 2.0, 4.0);
    ASSERT_EQ(r.vox().clips.size(), 3u) << "the stretch plays from its own clip";
    EXPECT_EQ(playedAt(r, 1.0), takeFile(4));
    EXPECT_EQ(playedAt(r, 3.0), takeFile(2));
    EXPECT_EQ(playedAt(r, 6.0), takeFile(4));
    const auto span = r.clips().getRangeSpan();
    ASSERT_TRUE(span.has_value()) << "the range stays selected";
    EXPECT_DOUBLE_EQ(span->startBeat, 2.0);
    EXPECT_DOUBLE_EQ(span->endBeat, 4.0);
    EXPECT_EQ(span->lane, r.laneId(1));
    const auto& lane = r.vox().takeLanes[1];
    const auto lit = synth::litSpansOf(r.vox(), lane, lane.clips.at(0), {0.5});
    ASSERT_EQ(lit.size(), 1u) << "the picked stretch of the lane is lit";
    EXPECT_NEAR(lit[0].startBeat, 2.0, 0.02);
    EXPECT_NEAR(lit[0].endBeat, 4.0, 0.02);

    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.vox().clips.size(), 1u) << "one undo step takes the whole swipe back";
    EXPECT_EQ(playedAt(r, 3.0), takeFile(4));
    ASSERT_TRUE(r.mc.getUndoManager().redo());
    EXPECT_EQ(r.vox().clips.size(), 3u);
    EXPECT_EQ(playedAt(r, 3.0), takeFile(2));
}

TEST(TimelineTakeLanesTests, ADragThatDoesNotMoveSwipesNothing) {
    TakeRig r;
    r.open();
    r.swipeByMouse(0, 2.0, 2.0);
    EXPECT_EQ(r.vox().clips.size(), 1u);
    EXPECT_EQ(playedAt(r, 2.5), takeFile(4));
    EXPECT_FALSE(r.clips().getRangeSpan().has_value());
}

TEST(TimelineTakeLanesTests, TheKeysMoveABarRangeAndSwipeIt) {
    TakeRig r;
    r.open();
    r.useRangeTool();
    auto* header = r.header(0);
    ASSERT_NE(header, nullptr);
    const auto key = [](int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); };
    const auto expectRange = [&r](double from, double to) {
        const auto span = r.clips().getRangeSpan();
        ASSERT_TRUE(span.has_value());
        EXPECT_DOUBLE_EQ(span->startBeat, from);
        EXPECT_DOUBLE_EQ(span->endBeat, to);
    };
    EXPECT_TRUE(header->keyPressed(key(juce::KeyPress::rightKey)));
    expectRange(0.0, 4.0); // the bar under the playhead
    EXPECT_TRUE(header->keyPressed(key(juce::KeyPress::rightKey)));
    expectRange(4.0, 8.0);
    EXPECT_TRUE(header->keyPressed(key(juce::KeyPress::leftKey)));
    expectRange(0.0, 4.0);
    EXPECT_TRUE(header->keyPressed(key(juce::KeyPress::rightKey, juce::ModifierKeys::shiftModifier)));
    expectRange(0.0, 8.0);
    EXPECT_TRUE(header->keyPressed(key(juce::KeyPress::leftKey, juce::ModifierKeys::shiftModifier)));
    expectRange(0.0, 4.0);
    EXPECT_EQ(playedAt(r, 1.0), takeFile(4)) << "picking a range plays nothing yet";
    EXPECT_TRUE(header->keyPressed(key(juce::KeyPress::returnKey)));
    EXPECT_EQ(playedAt(r, 1.0), takeFile(1)) << "bar one now plays take 1";
    EXPECT_EQ(playedAt(r, 6.0), takeFile(4));
    EXPECT_TRUE(header->keyPressed(key(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(r.clips().getRangeSpan().has_value());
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
    r.header(1)->onFocused(); // the lane that took focus is the active one
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress(juce::KeyPress::returnKey, commandAlt, 0)));
    EXPECT_EQ(playedAt(r, 1.0), takeFile(2)) << "the bar under the playhead (beat 0) comes from take 2";
    EXPECT_EQ(playedAt(r, 5.0), takeFile(4));
}

TEST(TimelineTakeLanesTests, KeepingTheCompositeDropsTheLanesAndLeavesTheClips) {
    TakeRig r;
    r.open();
    r.swipeByMouse(1, 2.0, 4.0);
    const int clips = (int)r.vox().clips.size();
    ASSERT_TRUE(r.lanes().keepComposite(r.track));
    EXPECT_TRUE(r.vox().takeLanes.empty());
    EXPECT_EQ((int)r.vox().clips.size(), clips);
    EXPECT_EQ(r.lanes().laneCount(r.track), 0);
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.vox().takeLanes.size(), 4u);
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
        auto* header = r.header(i);
        ASSERT_NE(header, nullptr);
        EXPECT_TRUE(header->getTitle().startsWith("Take " + juce::String(i + 1) + " of")) << header->getTitle();
        EXPECT_TRUE(header->getTooltip().isNotEmpty());
        EXPECT_TRUE(header->getWantsKeyboardFocus());
    }
}

TEST(TimelineTakeLanesTests, AProjectLoadedWithTakesComesBackWithItsLanesAndComp) {
    TakeRig r;
    r.open();
    r.swipeByMouse(2, 4.0, 8.0);
    const auto saved = r.doc().toVar();
    TakeRig fresh(false);
    ASSERT_TRUE(fresh.doc().fromVar(saved));
    fresh.track = r.track; // the loaded document carries the saved ids
    ASSERT_EQ(fresh.vox().takeLanes.size(), 4u);
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(fresh.vox().takeLanes[(size_t)i].name, r.vox().takeLanes[(size_t)i].name);
    EXPECT_EQ(playedAt(fresh, 6.0), takeFile(3));
    ASSERT_EQ(fresh.vox().clips.size(), r.vox().clips.size());
    for (size_t i = 0; i < r.vox().clips.size(); ++i) {
        EXPECT_EQ(fresh.vox().clips[i].assetRef, r.vox().clips[i].assetRef);
        EXPECT_DOUBLE_EQ(fresh.vox().clips[i].startBeat, r.vox().clips[i].startBeat);
        EXPECT_DOUBLE_EQ(fresh.vox().clips[i].lengthBeats, r.vox().clips[i].lengthBeats);
    }
    auto* button = fresh.panel->getTrackHeaderAt(0)->findChildWithID("trackTakesButton");
    ASSERT_NE(button, nullptr);
    EXPECT_TRUE(button->isVisible()) << "the Takes button shows on load";
    EXPECT_EQ(fresh.panel->getTrackHeaderAt(1)->getY(),
              fresh.panel->getTrackHeaderAt(0)->getY() + fresh.panel->getTrackHeaderAt(0)->getHeight())
        << "closed lanes reserve nothing";
}

// ---- The reorder drag on a lane's header. ----

TEST(TimelineTakeLanesTests, ALaneHeaderDropCommitsTheOrderTheLastDragEventShowed) {
    using namespace reorder_preview_commit;
    TakeRig r;
    r.open();
    std::vector<std::pair<std::int64_t, synth::ui::TakeHeader*>> rows;
    std::vector<std::int64_t> before;
    for (int i = 0; i < 4; ++i) {
        before.push_back(r.laneId(i).value);
        rows.emplace_back(r.laneId(i).value, r.header(i));
    }
    auto* dragged = rows[0].second;
    auto* list = dragged->getParentComponent();
    ASSERT_NE(list, nullptr);
    const juce::Point<float> press(40.0f, (float)dragged->getY() + 10.0f);
    const juce::Point<float> drop(40.0f, (float)rows[2].second->getY() + 10.0f);
    const auto local = [&](juce::Point<float> p) { return dragged->getLocalPoint(list, p); };
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);

    Probe<std::int64_t> probe;
    probe.send = [&](Phase phase, juce::Point<float> p) {
        if (phase == Phase::Down)
            dragged->mouseDown(makeClickEvent(*dragged, local(p), left));
        else if (phase == Phase::Drag)
            dragged->mouseDrag(makeDragEvent(*dragged, local(p), local(press), left));
        else
            dragged->mouseUp(makeClickEvent(*dragged, local(p), left));
    };
    probe.shown = [&] {
        std::vector<std::pair<std::int64_t, int>> items;
        for (const auto& [id, header] : rows)
            items.emplace_back(id, header->getY());
        return orderedByPosition(items);
    };
    probe.committed = [&] {
        std::vector<std::int64_t> ids;
        for (const auto& lane : r.vox().takeLanes)
            ids.push_back(lane.id.value);
        return ids;
    };
    const auto outcome = dragAndRelease(probe, press, straightPath(press, drop));
    expectCommitsWhatItPreviewed(outcome, before);
}

// ---- The S on each lane: solo one take, press again for the composite. ----

namespace {
synth::ui::TakeSoloButton& soloOf(TakeRig& r, int take) {
    auto* header = r.header(take);
    EXPECT_NE(header, nullptr);
    return header->soloButton();
}

// A real press and release through the button's own mouse handlers, at its centre.
void clickByMouse(juce::Component& c) {
    const juce::ModifierKeys left(juce::ModifierKeys::leftButtonModifier);
    const auto centre = c.getLocalBounds().toFloat().getCentre();
    c.mouseDown(makeClickEvent(c, centre, left));
    c.mouseUp(makeClickEvent(c, centre, juce::ModifierKeys()));
}
} // namespace

TEST(TimelineTakeLanesTests, EachLaneHasAnSAtTheRightOfItsNameWithARealHitArea) {
    TakeRig r;
    r.open();
    for (int i = 0; i < 4; ++i) {
        auto* header = r.header(i);
        auto& solo = soloOf(r, i);
        EXPECT_TRUE(solo.isShowing() || solo.isVisible()) << "take " << i + 1;
        EXPECT_GE(solo.getWidth(), 20);
        EXPECT_GE(solo.getHeight(), 14);
        EXPECT_TRUE(header->getLocalBounds().contains(solo.getBounds()));
        EXPECT_GT(solo.getX(), header->getWidth() / 2) << "at the right, beside the take name";
        EXPECT_EQ(solo.getButtonText(), "S");
        EXPECT_EQ(solo.findColour(juce::TextButton::buttonOnColourId), synth::theme::themeOf(solo).colors.trackSoloOn)
            << "lit in the solo colour the track header's S uses, not the accent";
    }
}

TEST(TimelineTakeLanesTests, ARealClickOnTheSSolosThatTakeAndAnotherClickPlaysTheCompositeAgain) {
    TakeRig r;
    r.open();
    EXPECT_FALSE(r.vox().soloLane.isValid());
    clickByMouse(soloOf(r, 1));
    EXPECT_EQ(r.vox().soloLane, r.laneId(1));
    EXPECT_TRUE(soloOf(r, 1).getToggleState()) << "its S is lit";
    EXPECT_FALSE(soloOf(r, 0).getToggleState());
    EXPECT_EQ(synth::clipsAsPlayed(r.vox()).size(), 1u);
    EXPECT_EQ(synth::clipsAsPlayed(r.vox())[0].assetRef, "Audio/take-2.wav");

    clickByMouse(soloOf(r, 3)); // another take replaces it: one soloed per track
    EXPECT_EQ(r.vox().soloLane, r.laneId(3));
    EXPECT_FALSE(soloOf(r, 1).getToggleState());
    EXPECT_TRUE(soloOf(r, 3).getToggleState());

    clickByMouse(soloOf(r, 3));
    EXPECT_FALSE(r.vox().soloLane.isValid());
    EXPECT_FALSE(soloOf(r, 3).getToggleState());
}

TEST(TimelineTakeLanesTests, SpaceAndEnterOnAFocusedSToggleItAtOnce) {
    TakeRig r;
    r.open();
    auto& solo = soloOf(r, 2);
    EXPECT_TRUE(solo.getWantsKeyboardFocus()) << "Tab reaches it";
    EXPECT_FALSE(solo.getMouseClickGrabsKeyboardFocus()) << "a click never pulls the keys off the row";
    EXPECT_TRUE(solo.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_EQ(r.vox().soloLane, r.laneId(2));
    EXPECT_TRUE(solo.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(r.vox().soloLane.isValid());
}

TEST(TimelineTakeLanesTests, TheSoloKeyIsRebindableDefaultsToTAndSolosTheActiveLane) {
    ShortcutManager manager;
    manager.resetToDefaults();
    EXPECT_EQ(manager.getBinding("timelineSoloTake"), juce::KeyPress('t', juce::ModifierKeys(), 0));

    TakeRig r;
    r.open();
    r.panel->focusTrackRow(r.track);
    EXPECT_FALSE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0))) << "no lane is active yet";
    r.header(2)->onFocused();
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0)));
    EXPECT_EQ(r.vox().soloLane, r.laneId(2));
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0)));
    EXPECT_FALSE(r.vox().soloLane.isValid()) << "the same key again plays the composite";

    soloOf(r, 1).onFocused(); // focus on an S makes its lane the active one
    ASSERT_TRUE(r.panel->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 0)));
    EXPECT_EQ(r.vox().soloLane, r.laneId(1));
}

TEST(TimelineTakeLanesTests, TheSHasATooltipATitleAndAToggledStateForTheScreenReader) {
    TakeRig r;
    r.open();
    const auto trackName = r.doc().getTrack(r.track)->name;
    auto& solo = soloOf(r, 1);
    EXPECT_EQ(solo.getTitle(), "Solo Take 2 of " + trackName);
    EXPECT_EQ(solo.getTooltip(), "Solo this take (T)");
    EXPECT_TRUE(solo.isToggleable()) << "the screen reader gets on and off";
    EXPECT_FALSE(solo.getToggleState());
    r.lanes().toggleSolo(r.row(1));
    EXPECT_TRUE(solo.getToggleState());
}

TEST(TimelineTakeLanesTests, SoloIsOneUndoStepLikeTheTrackSoloAndIsSavedWithTheProject) {
    TakeRig r;
    r.open();
    clickByMouse(soloOf(r, 1));
    ASSERT_EQ(r.vox().soloLane, r.laneId(1));
    const auto saved = r.doc().toVar();
    TakeRig fresh(false);
    ASSERT_TRUE(fresh.doc().fromVar(saved));
    fresh.track = r.track; // the loaded document carries the saved ids
    EXPECT_EQ(fresh.vox().soloLane, fresh.laneId(1)) << "the audition state comes back with the file";

    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_FALSE(r.vox().soloLane.isValid());
    EXPECT_TRUE(r.mc.getUndoManager().redo());
    EXPECT_EQ(r.vox().soloLane, r.laneId(1));
}

TEST(TimelineTakeLanesTests, ACompClipOfASoloedTrackDrawsTheTakeSoloHint) {
    TakeRig r;
    r.open();
    EXPECT_EQ(synth::clipLabelOf(r.vox(), r.vox().clips.at(0)), r.vox().clips.at(0).name);
    r.lanes().toggleSolo(r.row(1));
    EXPECT_EQ(synth::clipLabelOf(r.vox(), r.vox().clips.at(0)), "Take 2 (solo)");
}
