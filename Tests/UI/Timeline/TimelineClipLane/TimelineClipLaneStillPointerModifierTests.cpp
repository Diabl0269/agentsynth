// TimelineClipLaneStillPointerModifierTests.cpp -- Option pressed or let go while a clip drag is held with the pointer
// parked in the middle of the lane: the OS does not always send modifierKeysChanged then, so the drag's own display
// frames must read the live key state. These tests send no modifier event at all: they change the held keys and run
// one frame of the lane's edge timer.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/PointerState.h"

namespace {

constexpr int kAlt = juce::ModifierKeys::altModifier;

// A clip [2, 6) in a section [0, 8), grabbed at its centre and dragged three beats right (it would end at 9).
struct StillRig : ClipLaneFixture {
    ClipId clip;
    synth::SectionId section;
    juce::Point<float> anchor;
    juce::Point<float> dragged;

    StillRig() {
        const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
        clip = doc.addClip(track, 2.0, 4.0, "Clip");
        section = doc.makeSection(0.0, 8.0, "starter", 0xff00ff00, 0.5);
        lane.refreshFromDoc();
        anchor = centreOf(lane.getClipRect(clip));
        dragged = {anchor.x + 120.0f, anchor.y};
    }
    void startMoveDrag() {
        lane.mouseDown(leftClick(lane, anchor));
        lane.mouseDrag(leftDrag(lane, {anchor.x + 20.0f, anchor.y}, anchor));
        lane.mouseDrag(leftDrag(lane, dragged, anchor));
    }
};

} // namespace

// Regression test for FRO2497: with the pointer still, Option pressed or released during a clip drag changed nothing
// until the mouse moved, because only modifierKeysChanged() was listening and the OS did not always send it.
TEST(TimelineClipLaneStillPointerModifier, OptionHeldOrLetGoWithThePointerStillFlipsAClipMoveBetweenCopyAndMove) {
    StillRig r;
    r.startMoveDrag();
    ASSERT_FALSE(r.lane.isCopyDragForTest());
    ASSERT_TRUE(r.lane.isDragInProgress());
    {
        const synth::ui::ScopedSyntheticModifiers optionDown{juce::ModifierKeys(kAlt)};
        r.lane.tickAutoScrollForTest(); // no mouse event, no modifierKeysChanged
        EXPECT_TRUE(r.lane.isCopyDragForTest());
        EXPECT_GT(r.lane.getCopyGhostFadeForTest(), 0.0f);
        EXPECT_EQ(r.lane.getDragGhostRectsForTest().size(), 1u);
        EXPECT_FALSE(r.lane.isAutoScrollTimerRunningForTest()) << "the pointer is not in an edge zone: nothing scrolls";
    }
    r.lane.tickAutoScrollForTest(); // the key is up again
    EXPECT_FALSE(r.lane.isCopyDragForTest());
    EXPECT_TRUE(r.lane.getDragGhostRectsForTest().empty());

    {
        const synth::ui::ScopedSyntheticModifiers optionDown{juce::ModifierKeys(kAlt)};
        r.lane.tickAutoScrollForTest();
        ASSERT_TRUE(r.lane.isCopyDragForTest());
        r.lane.mouseUp(
            leftDrag(r.lane, r.dragged, r.anchor)); // the release event carries no Option: the live mode wins
    }
    EXPECT_EQ(r.doc.getTrackForClip(r.clip)->clips.size(), 2u) << "a copy was made";
    EXPECT_DOUBLE_EQ(r.doc.getClip(r.clip)->startBeat, 2.0);
    EXPECT_DOUBLE_EQ(r.doc.getSection(r.section)->lengthBeats, 12.0);
}

TEST(TimelineClipLaneStillPointerModifier, OptionHeldOrLetGoWithThePointerStillFlipsAnEdgeDragBetweenTrimAndStretch) {
    StillRig r;
    r.doc.addNote(r.clip, makeNote(0.0, 60, 1.0));
    r.lane.refreshFromDoc();
    const auto rect = r.lane.getClipRect(r.clip);
    const juce::Point<float> edge((float)rect.getRight() - 3.0f, (float)rect.getCentreY());
    const juce::Point<float> dragged(edge.x - 40.0f, edge.y);
    r.lane.mouseDown(leftClick(r.lane, edge));
    r.lane.mouseDrag(leftDrag(r.lane, dragged, edge));
    ASSERT_TRUE(r.lane.getSizingReadoutForTest().isEmpty()) << "Trim says nothing";
    {
        const synth::ui::ScopedSyntheticModifiers optionDown{juce::ModifierKeys(kAlt)};
        r.lane.tickAutoScrollForTest();
        EXPECT_EQ(r.lane.getSizingReadoutForTest(), "75%") << "a one-off stretch";
    }
    r.lane.tickAutoScrollForTest();
    EXPECT_TRUE(r.lane.getSizingReadoutForTest().isEmpty()) << "back to the Sizing field's mode";
    r.lane.mouseUp(leftDrag(r.lane, dragged, edge));
}
