// A clip dragged to the lane's edge with a coarse snap stays inside the view: the dragged edge never rounds to a grid
// line past the edge, on every held tick and at the release, with the pointer at the edge and far past it.
#include "TimelineClipLaneTestFixture.h"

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
