// TimelineClipLaneDropSettleTests.cpp -- a dropped clip drag (move or Option copy) settles where the drag showed it:
// no clip glides from where it was before the drag and no landed copy grows in, even when the drop stamps the section's
// other repeat (docs/layout/undo-glide.md "Points, dots and clips"). Undo and redo still glide. The lane is refreshed
// on every doc notification, the way the timeline panel does it, and the real mouse path drives the drag.
#include "TimelineClipLaneTestFixture.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"

using synth::SectionDropMode;
using synth::TrackId;
using synth::ui::AnimationMode;

namespace {

constexpr double kSpb = 0.5;
constexpr int kAlt = juce::ModifierKeys::altModifier;

struct ModeGuard {
    explicit ModeGuard(AnimationMode mode) { synth::ui::setAnimationMode(mode); }
    ~ModeGuard() { synth::ui::setAnimationMode(AnimationMode::followSystem); }
};

// Track A: a Verse [0, 8) holding c0 [0, 2) and c1 [4, 2), and (with `repeat`) the Verse again at [8, 16), whose
// clips are the stamped copies of c0 and c1.
struct DropRig
    : ClipLaneFixture
    , TimelineDoc::Listener {
    TrackId a;
    ClipId c0, c1;
    synth::SectionId verse;

    explicit DropRig(bool repeat) {
        a = doc.addTrack(TrackKind::Midi, "A");
        c0 = doc.addClip(a, 0.0, 2.0, "c0");
        doc.addNote(c0, makeNote(0.0, 60));
        c1 = doc.addClip(a, 4.0, 2.0, "c1");
        doc.addNote(c1, makeNote(0.0, 64));
        verse = doc.makeSection(0.0, 8.0, "Verse", 0, kSpb);
        if (repeat)
            doc.placeSection(verse, 8.0, SectionDropMode::MakeRoom, kSpb);
        lane.refreshFromDoc();
        doc.addListener(this);
        lane.getClipGlideForTest().forceAnimateForTest(true);
        lane.getEnterExitForTest().forceAnimateForTest(true);
        settle();
    }
    ~DropRig() override { doc.removeListener(this); }
    void timelineChanged(const TimelineDoc&) override { lane.refreshFromDoc(); }

    void settle() {
        lane.getClipGlideForTest().stepForTest(2000.0);
        lane.getEnterExitForTest().stepForTest(2000.0);
    }
    std::vector<ClipId> clipsIn(double from, double to) const {
        std::vector<ClipId> out;
        for (const auto& clip : doc.getTrack(a)->clips)
            if (clip.startBeat >= from && clip.startBeat < to)
                out.push_back(clip.id);
        return out;
    }
    // Selects `ids` and drags `grab` right by `beats` with a stop at every grid line, then lets the glides of the
    // drag itself land, so what remains after the release is only what the drop starts.
    void dragSelection(const std::vector<ClipId>& ids, ClipId grab, double beats, int flags = 0) {
        selection.setSelection(ids);
        const auto anchor = centreOf(lane.getClipRect(grab));
        lane.mouseDown(leftClick(lane, anchor, flags));
        for (int step = 1; step <= (int)beats; ++step)
            lane.mouseDrag(leftDrag(lane, {anchor.x + (float)step * 40.0f, anchor.y}, anchor, flags));
        settle();
        drawnAtRelease.clear();
        for (const auto& clip : doc.getTrack(a)->clips)
            drawnAtRelease[clip.id.value] = lane.getDrawnClipRectForTest(clip.id);
        ghostsAtRelease = lane.getDragGhostRectsForTest();
        lane.mouseUp(leftDrag(lane, {anchor.x + (float)beats * 40.0f, anchor.y}, anchor, flags));
    }
    // Every clip the drop put down (`landed`) is drawn where it rests at the first frame after the release.
    void expectSettled(const std::vector<ClipId>& landed) const {
        for (const auto id : landed) {
            ASSERT_NE(doc.getClip(id), nullptr);
            EXPECT_EQ(lane.getDrawnClipRectForTest(id), lane.getClipRect(id))
                << "clip " << id.value << " at beat " << doc.getClip(id)->startBeat
                << " replays a move instead of staying where it was dropped";
        }
    }

    std::map<std::int64_t, juce::Rectangle<int>> drawnAtRelease;
    std::vector<juce::Rectangle<int>> ghostsAtRelease;
};

} // namespace

// Regression test for FRO2598: after a two-clip drag, the clip whose section repeat was stamped by the drop glided
// again from where it was before the drag.
TEST(TimelineClipLaneDropSettle, MovingTwoClipsInARepeatedSectionLandsBothWhereTheDragShowedThem) {
    ModeGuard full(AnimationMode::full);
    DropRig r(true);
    const auto c1Repeat = r.clipsIn(12.0, 13.0);
    ASSERT_EQ(c1Repeat.size(), 1u);
    r.dragSelection({r.c1, c1Repeat.front()}, r.c1, 1.0);

    ASSERT_DOUBLE_EQ(r.doc.getClip(r.c1)->startBeat, 5.0);
    EXPECT_EQ(r.lane.getDrawnClipRectForTest(r.c1), r.drawnAtRelease[r.c1.value]);
    r.expectSettled(r.clipsIn(0.0, 16.0));
}

TEST(TimelineClipLaneDropSettle, MovingTwoClipsOfOneRepeatStampsTheOtherRepeatButNotTheDraggedOnes) {
    ModeGuard full(AnimationMode::full);
    DropRig r(true);
    r.dragSelection({r.c0, r.c1}, r.c1, 1.0);

    ASSERT_DOUBLE_EQ(r.doc.getClip(r.c1)->startBeat, 5.0);
    r.expectSettled({r.c0, r.c1});
}

TEST(TimelineClipLaneDropSettle, MovingTwoClipsWithNoRepeatLandsBothAtOnce) {
    ModeGuard full(AnimationMode::full);
    DropRig r(false);
    r.dragSelection({r.c0, r.c1}, r.c1, 1.0);

    ASSERT_DOUBLE_EQ(r.doc.getClip(r.c1)->startBeat, 5.0);
    r.expectSettled({r.c0, r.c1});
}

// Regression test for FRO2598: an Option copy of two clips grew its right copy in from nothing after the drop, though
// the drag had already shown it there as a faded ghost.
TEST(TimelineClipLaneDropSettle, CopyingTwoClipsLandsTheCopiesWhereTheirGhostsWereWithNoGrowIn) {
    ModeGuard full(AnimationMode::full);
    for (const bool repeat : {false, true}) {
        SCOPED_TRACE(repeat ? "repeated section" : "one section");
        DropRig r(repeat);
        r.dragSelection({r.c0, r.c1}, r.c1, 1.0, kAlt);
        ASSERT_EQ(r.ghostsAtRelease.size(), 2u);

        const auto copies = r.selection.getSelected();
        ASSERT_EQ(copies.size(), 2u);
        r.expectSettled(copies);
        r.expectSettled({r.c0, r.c1});
        for (const auto id : copies) {
            const auto rest = r.lane.getClipRect(id);
            EXPECT_TRUE(std::find(r.ghostsAtRelease.begin(), r.ghostsAtRelease.end(), rest) != r.ghostsAtRelease.end())
                << "the copy lands on its ghost";
        }
    }
}

TEST(TimelineClipLaneDropSettle, CopyingAClipAndItsRepeatLandsBothCopiesWithNoGrowIn) {
    ModeGuard full(AnimationMode::full);
    DropRig r(true);
    const auto c1Repeat = r.clipsIn(12.0, 13.0);
    ASSERT_EQ(c1Repeat.size(), 1u);
    r.dragSelection({r.c1, c1Repeat.front()}, r.c1, 1.0, kAlt);

    const auto copies = r.selection.getSelected();
    ASSERT_FALSE(copies.empty());
    r.expectSettled(copies);
    r.expectSettled(r.clipsIn(5.0, 6.0));
    r.expectSettled(r.clipsIn(13.0, 14.0));
}

TEST(TimelineClipLaneDropSettle, UndoAndRedoOfADropStillGlide) {
    ModeGuard full(AnimationMode::full);
    DropRig r(true);
    r.dragSelection({r.c0, r.c1}, r.c1, 1.0);
    const auto landed = r.lane.getClipRect(r.c1);

    r.undo.undo();
    ASSERT_DOUBLE_EQ(r.doc.getClip(r.c1)->startBeat, 4.0);
    EXPECT_TRUE(r.lane.getClipGlideForTest().isAnimating());
    EXPECT_EQ(r.lane.getDrawnClipRectForTest(r.c1).getX(), landed.getX()) << "undo glides back from the drop";
    r.settle();

    r.undo.redo();
    EXPECT_TRUE(r.lane.getClipGlideForTest().isAnimating());
    EXPECT_NE(r.lane.getDrawnClipRectForTest(r.c1), r.lane.getClipRect(r.c1)) << "redo glides forward again";
}
