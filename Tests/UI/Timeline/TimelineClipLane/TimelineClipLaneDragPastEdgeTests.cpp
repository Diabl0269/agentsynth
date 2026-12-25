// A clip dragged to the lane's edge with a coarse snap stays inside the view: the dragged edge never rounds to a grid
// line past the edge, on every held tick and at the release, with the pointer at the edge and far past it.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Timeline/SectionLimitHint.h"
#include <algorithm>
#include <cmath>

namespace {

constexpr double kPastPx[] = {1199.0, 1240.0, 1600.0}; // the edge pixel, 40 px past, 400 px past

// Holds the pointer at `x` for a few ticks, calling `check` after the drag event and after each tick.
template <typename Check>
void holdAt(ClipLaneFixture& f, float x, float y, juce::Point<float> anchor, Check check) {
    f.lane.mouseDrag(leftDrag(f.lane, {x, y}, anchor));
    check("drag");
    for (int tick = 0; tick < 12; ++tick) {
        f.lane.tickAutoScrollForTest();
        check("tick");
    }
}

} // namespace

// Regression test for FRO1825: a Bar snap rounded a moved clip's start to the next bar line past the right edge.
TEST(TimelineClipLaneDragPastEdge, AMovedClipStaysInsideTheViewAtTheRightEdgeWithABarSnap) {
    for (const double px : kPastPx) {
        ClipLaneFixture f; // 1200 px wide, 40 px per beat
        f.state.snap = TimelineViewState::Snap::Bar;
        const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
        const auto clipId = f.doc.addClip(trackId, 3.0, 4.0, "Clip");
        f.selection.setSelection({clipId});
        const auto anchor = centreOf(f.lane.getClipRect(clipId));
        const double grab = f.state.xToBeat((double)anchor.x) - 3.0;

        f.lane.mouseDown(leftClick(f.lane, anchor));
        holdAt(f, (float)px, anchor.y, anchor, [&](const char* when) {
            const auto shown = f.lane.getEffectiveGeometryForTest(clipId);
            ASSERT_TRUE(shown.has_value());
            EXPECT_LE(shown->first + grab, f.state.xToBeat(1199.0) + 1e-9)
                << when << " at " << px << ": the grabbed spot is past the right edge";
        });
        EXPECT_GT(f.state.firstVisibleBeat, 0.0) << "the view followed";
        f.lane.mouseUp(leftDrag(f.lane, {(float)px, anchor.y}, anchor));
        EXPECT_LE(f.doc.getClip(clipId)->startBeat + grab, f.state.xToBeat(1199.0) + 1e-9)
            << "the clip landed past the right edge at " << px;
    }
}

TEST(TimelineClipLaneDragPastEdge, AClipEndDraggedPastTheRightEdgeStaysInsideTheViewWithABarSnap) {
    for (const double px : kPastPx) {
        ClipLaneFixture f;
        f.state.snap = TimelineViewState::Snap::Bar;
        const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
        const auto clipId = f.doc.addClip(trackId, 3.0, 4.0, "Clip");
        f.selection.setSelection({clipId});
        const auto rect = f.lane.getClipRect(clipId);
        const juce::Point<float> grip((float)rect.getRight() - 2.0f, (float)rect.getCentreY());

        f.lane.mouseDown(leftClick(f.lane, grip));
        holdAt(f, (float)px, grip.y, grip, [&](const char* when) {
            const auto shown = f.lane.getEffectiveGeometryForTest(clipId);
            ASSERT_TRUE(shown.has_value());
            EXPECT_LE(shown->first + shown->second, f.state.xToBeat(1199.0) + 1e-9)
                << when << " at " << px << ": the clip's end is past the right edge";
        });
        f.lane.mouseUp(leftDrag(f.lane, {(float)px, grip.y}, grip));
        const auto* clip = f.doc.getClip(clipId);
        EXPECT_LE(clip->startBeat + clip->lengthBeats, f.state.xToBeat(1199.0) + 1e-9) << "landed past the edge";
    }
}

TEST(TimelineClipLaneDragPastEdge, AClipStartDraggedPastTheLeftEdgeStaysInsideTheViewWithABarSnap) {
    for (const double px : {0.0, -40.0, -400.0}) {
        ClipLaneFixture f;
        f.state.snap = TimelineViewState::Snap::Bar;
        f.state.firstVisibleBeat = 45.0; // room to scroll back
        const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
        const auto clipId = f.doc.addClip(trackId, 47.0, 8.0, "Clip");
        f.selection.setSelection({clipId});
        const auto rect = f.lane.getClipRect(clipId);
        const juce::Point<float> grip((float)rect.getX() + 2.0f, (float)rect.getCentreY());

        f.lane.mouseDown(leftClick(f.lane, grip));
        holdAt(f, (float)px, grip.y, grip, [&](const char* when) {
            const auto shown = f.lane.getEffectiveGeometryForTest(clipId);
            ASSERT_TRUE(shown.has_value());
            EXPECT_GE(shown->first, f.state.xToBeat(0.0) - 1e-9)
                << when << " at " << px << ": the clip's start is before the left edge";
        });
        f.lane.mouseUp(leftDrag(f.lane, {(float)px, grip.y}, grip));
        EXPECT_GE(f.doc.getClip(clipId)->startBeat, f.state.xToBeat(0.0) - 1e-9) << "landed before the left edge";
    }
}

TEST(TimelineClipLaneDragPastEdge, ZoomedInWithNoBarLineInViewTheClipStillStaysInsideTheView) {
    ClipLaneFixture f;
    f.state.snap = TimelineViewState::Snap::Bar;
    f.state.pixelsPerBeat = 400.0; // 3 beats in view: a bar line is not always on screen
    f.state.firstVisibleBeat = 5.0;
    const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clipId = f.doc.addClip(trackId, 5.5, 0.5, "Clip");
    f.selection.setSelection({clipId});
    const auto anchor = centreOf(f.lane.getClipRect(clipId));
    const double grab = f.state.xToBeat((double)anchor.x) - 5.5;

    f.lane.mouseDown(leftClick(f.lane, anchor));
    f.lane.mouseDrag(leftDrag(f.lane, {1199.0f, anchor.y}, anchor));
    const auto shown = f.lane.getEffectiveGeometryForTest(clipId);
    ASSERT_TRUE(shown.has_value());
    EXPECT_LE(shown->first + grab, f.state.xToBeat(1199.0) + 1e-9);
    EXPECT_GE(shown->first + grab, f.state.xToBeat(0.0));
    f.lane.mouseUp(leftDrag(f.lane, {1199.0f, anchor.y}, anchor));
}

// The start of the timeline is the other limit: a drag left past beat 0 is drawn standing there.
namespace {

constexpr const char* kHint = "Starts at bar 1";

struct StartRig : ClipLaneFixture {
    ClipId first, second;
    juce::Point<float> down;

    StartRig() {
        const auto track = doc.addTrack(TrackKind::Midi, "Lead");
        first = doc.addClip(track, 2.0, 4.0, "A");
        second = doc.addClip(track, 8.0, 4.0, "B");
    }
    void press(ClipId id, float intoClip, int flags = 0) {
        const auto rect = lane.getClipRect(id);
        down = {(float)rect.getX() + intoClip, (float)rect.getCentreY()};
        lane.mouseDown(leftClick(lane, down, flags));
    }
    void dragTo(float x, int flags = 0) { lane.mouseDrag(leftDrag(lane, {x, down.y}, down, flags)); }
    void release(float x, int flags = 0) { lane.mouseUp(leftDrag(lane, {x, down.y}, down, flags)); }
    // The drawn left edges of the dragged clips (their ghosts in a copy drag), leftmost first.
    std::vector<ClipId> dragged;
    std::vector<int> drawnLefts() const {
        std::vector<int> lefts;
        for (const auto& rect : lane.getDragGhostRectsForTest())
            lefts.push_back(rect.getX());
        if (lefts.empty())
            for (const auto id : dragged)
                lefts.push_back(lane.getDrawnClipRectForTest(id).getX());
        std::sort(lefts.begin(), lefts.end());
        return lefts;
    }
    juce::String hint() const { return lane.getLimitHint().getShownText(); }
    double startOf(ClipId id) const { return doc.getClip(id)->startBeat; }
};

// Regression test for FRO2779: a drag left of beat 0 gave no sign that the timeline ends there.
TEST(TimelineStartLimit, AClipDraggedPastTheStartStandsAtBeatZeroAndSaysWhy) {
    StartRig f;
    f.dragged = {f.first};
    f.press(f.first, 60.0f);
    f.dragTo(60.0f + 120.0f);
    const auto rest = f.drawnLefts();
    ASSERT_EQ(rest.size(), 1u);
    f.dragTo(-300.0f);
    EXPECT_GE(f.drawnLefts().front(), (int)f.state.beatToX(0.0));
    EXPECT_EQ(f.hint(), kHint);
    f.dragTo(60.0f + 120.0f);
    EXPECT_EQ(f.drawnLefts(), rest) << "dragging back is exact";
    EXPECT_TRUE(f.hint().isEmpty());
    f.dragTo(-300.0f);
    f.release(-300.0f);
    EXPECT_DOUBLE_EQ(f.startOf(f.first), 0.0);
    EXPECT_TRUE(f.hint().isEmpty());
}

// The hint is told by where the clip would start, not by the pointer: grabbed near its end, a clip runs out of room
// while the pointer is still well inside the lane.
TEST(TimelineStartLimit, TheHintFollowsTheClipsStartNotThePointer) {
    StartRig f;
    f.press(f.second, 150.0f); // B starts at x 320, grabbed 150 px in
    f.dragTo(170.0f);
    EXPECT_TRUE(f.hint().isEmpty()) << "it would start at beat 0.5";
    f.dragTo(100.0f);
    EXPECT_EQ(f.hint(), kHint);
}

TEST(TimelineStartLimit, AGroupKeepsItsSpacingAgainstTheStartAndComesBackExactly) {
    for (const int flags : {0, (int)juce::ModifierKeys::altModifier}) {
        SCOPED_TRACE(flags != 0 ? "Option-drag copy" : "move");
        StartRig f;
        f.selection.setSelection({f.first, f.second});
        f.dragged = {f.first, f.second};
        f.press(f.second, 100.0f, flags); // grabbed by the one that is NOT leftmost
        f.dragTo(420.0f + 40.0f, flags);
        const auto rest = f.drawnLefts();
        ASSERT_EQ(rest.size(), 2u);
        f.dragTo(-500.0f, flags);
        const auto pinned = f.drawnLefts();
        EXPECT_GE(pinned[0], (int)f.state.beatToX(0.0));
        EXPECT_EQ(pinned[1] - pinned[0], rest[1] - rest[0]) << "the group moves as one";
        EXPECT_EQ(f.hint(), kHint);
        f.dragTo(420.0f + 40.0f, flags);
        EXPECT_EQ(f.drawnLefts(), rest);
        f.lane.cancelDrag();
        EXPECT_TRUE(f.hint().isEmpty());
        EXPECT_DOUBLE_EQ(f.startOf(f.first), 2.0);
    }
}

TEST(TimelineStartLimit, AScrolledLaneClampsAtBeatZeroNotAtItsLeftEdge) {
    StartRig f;
    f.state.firstVisibleBeat = 1.0;
    f.dragged = {f.first};
    f.press(f.first, 100.0f); // far enough in that the clip runs out of room before the pointer does
    f.dragTo(-500.0f);
    EXPECT_GE(f.drawnLefts().front(), (int)std::floor(f.state.beatToX(0.0)));
    EXPECT_EQ(f.hint(), kHint);
}

} // namespace
