// A note dragged to the roll's edge with a coarse snap stays inside the view: no drawn or dropped note edge rounds to a
// grid line past the edge, with the pointer at the edge and far past it.
#include "PianoRollTestHelpers.h"

namespace {
constexpr float kPastPx[] = {-2.0f, 40.0f, 400.0f}; // from the grid's right edge: just inside, 40 px past, 400 past
}

// Regression test for FRO1825: a Bar snap rounded a moved note to the next bar line past the right edge.
TEST(PianoRollDragPastEdge, AMovedNoteStaysInsideTheViewAtTheRightEdgeWithABarSnap) {
    for (const float past : kPastPx) {
        PianoRollFixture f;
        setSnap(f, TimelineViewState::Snap::Bar);
        const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
        const auto clipId = f.doc.addClip(trackId, 0.0, 128.0, "Clip");
        f.open(clipId);
        const auto id = f.doc.addNote(clipId, makeNote(2.0, 60, 1.0));
        const auto anchor = centreOf(f.roll.getNoteRect(id));
        const auto grid = f.roll.getNoteGridBounds();
        const double grab = f.roll.xToBeat((double)anchor.x) - 2.0;
        const juce::Point<float> to((float)grid.getRight() + past, anchor.y);

        f.roll.mouseDown(leftClick(f.roll, anchor));
        f.roll.mouseDrag(leftDrag(f.roll, to, anchor));
        for (int tick = 0; tick < 12; ++tick) {
            f.roll.tickAutoScrollForTest();
            const auto shown = f.roll.getShownGeometryForTest(id);
            EXPECT_LE(shown.startBeat + grab, f.roll.xToBeat((double)grid.getRight() - 1.0) + 1e-9)
                << "tick " << tick << " at " << past << ": the grabbed spot is past the right edge";
        }
        EXPECT_GT(f.roll.getFirstVisibleBeat(), 0.0) << "the view followed";
        f.roll.mouseUp(leftDrag(f.roll, to, anchor));
        EXPECT_LE(f.doc.getNote(id)->startBeat + grab, f.roll.xToBeat((double)grid.getRight() - 1.0) + 1e-9)
            << "the note landed past the right edge at " << past;
    }
}

TEST(PianoRollDragPastEdge, ANoteEndDraggedPastTheRightEdgeStaysInsideTheViewWithABarSnap) {
    for (const float past : kPastPx) {
        PianoRollFixture f;
        setSnap(f, TimelineViewState::Snap::Bar);
        const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
        const auto clipId = f.doc.addClip(trackId, 0.0, 128.0, "Clip");
        f.open(clipId);
        const auto id = f.doc.addNote(clipId, makeNote(2.0, 60, 4.0));
        const auto rect = f.roll.getNoteRect(id);
        const juce::Point<float> grip((float)rect.getRight() - 2.0f, (float)rect.getCentreY());
        const auto grid = f.roll.getNoteGridBounds();
        const juce::Point<float> to((float)grid.getRight() + past, grip.y);

        f.roll.mouseDown(leftClick(f.roll, grip));
        f.roll.mouseDrag(leftDrag(f.roll, to, grip));
        for (int tick = 0; tick < 12; ++tick) {
            f.roll.tickAutoScrollForTest();
            const auto shown = f.roll.getShownGeometryForTest(id);
            EXPECT_LE(shown.startBeat + shown.lengthBeats, f.roll.xToBeat((double)grid.getRight() - 1.0) + 1e-9)
                << "tick " << tick << " at " << past << ": the note's end is past the right edge";
        }
        f.roll.mouseUp(leftDrag(f.roll, to, grip));
        const auto* note = f.doc.getNote(id);
        EXPECT_LE(note->startBeat + note->lengthBeats, f.roll.xToBeat((double)grid.getRight() - 1.0) + 1e-9)
            << "the note's end landed past the right edge at " << past;
    }
}

TEST(PianoRollDragPastEdge, ABoxHeldAtTheTopEdgeKeepsItsCornerOnTheNotesWhileTheRollScrolls) {
    PianoRollFixture f;
    const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clipId = f.doc.addClip(trackId, 0.0, 16.0, "Clip");
    f.open(clipId);
    const auto id = f.doc.addNote(clipId, makeNote(1.0, 60, 1.0));
    const auto note = f.roll.getNoteRect(id);
    const auto grid = f.roll.getNoteGridBounds();
    const juce::Point<float> from((float)note.getRight() + 40.0f, (float)note.getBottom() + 2.0f);
    const juce::Point<float> to((float)note.getX() - 4.0f, (float)grid.getY() + 1.0f);

    f.roll.mouseDown(leftClick(f.roll, from));
    f.roll.mouseDrag(leftDrag(f.roll, to, from));
    ASSERT_EQ(f.roll.getSelectedNoteCount(), 1);
    const double top = f.roll.getTopRowPositionForTest();
    for (int tick = 0; tick < 120; ++tick)
        f.roll.tickAutoScrollForTest();
    ASSERT_GT(f.roll.getTopRowPositionForTest(), top + 12.0) << "the view scrolled well past the note";
    EXPECT_EQ(f.roll.getSelectedNoteCount(), 1) << "the note the box started around is still inside it";
    f.roll.mouseUp(leftDrag(f.roll, to, from));
    EXPECT_EQ(f.roll.getSelectedNoteCount(), 1);
}
