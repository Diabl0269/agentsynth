// TimelineClipLaneTrackMoveGlideTests.cpp: clips stay with their track's row while the rows move
// (docs/layout/undo-glide.md "Points, dots and clips"). A row that an undo or redo brings back carries its picture, so
// the clips in it do not glide on their own; a reorder (its undo, or the move keys) glides each clip from where its row
// stood. The panel is off-screen, so the glide is forced on and stepped by hand.
#include "../NestedFolderRig.h"
#include "AppUndoManager.h"
#include "UI/Layout/ExitEnterList/ExitEnterListMotion.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReorderDrag/ReorderDragAnimator.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include <gtest/gtest.h>
#include <map>

using synth::ClipId;
using synth::TrackId;

namespace {

// song[ kit[ kick snare ] bass ] keys lead, with a clip on every track.
struct ClipRowRig : NestedFolderRig {
    std::map<std::int64_t, ClipId> clips;
    synth::ui::TimelineClipLaneArea& lane;

    ClipRowRig()
        : lane(panel->getClipLaneArea()) {
        for (const auto id : {kick, snare, bass, keys, lead})
            clips[id.value] = doc().addClip(id, 1.0, 2.0, "clip");
        glide().forceAnimateForTest(true);
        lane.getEnterExitForTest().forceAnimateForTest(true);
        panel->forceTrackGlideForTest(true);
    }

    synth::ui::KeyedRectTween& glide() { return lane.getClipGlideForTest(); }
    AppUndoManager& undo() { return mc.getUndoManager(); }
    void edit(const std::function<void()>& change) {
        undo().beginNewTransaction();
        ASSERT_TRUE(undo().recordTimelineChange(doc(), change));
        settle();
    }
    void settle() {
        panel->getTrackListMotionForTest().finishNow();
        glide().completeForTest();
        land();
    }
    void flatten() {
        edit([this] { doc().ungroupFolder(song); });
        edit([this] { doc().ungroupFolder(kit); });
    }
    juce::Rectangle<int> drawn(TrackId id) { return lane.getDrawnClipRectForTest(clips[id.value]); }
    juce::Rectangle<int> resting(TrackId id) { return lane.getClipRect(clips[id.value]); }
    std::map<std::int64_t, int> drawnYs() {
        std::map<std::int64_t, int> ys;
        for (const auto& t : doc().getTracks())
            if (t.kind != synth::TrackKind::Folder)
                ys[t.id.value] = drawn(t.id).getY();
        return ys;
    }
    bool pressMove(int key) { return panel->keyPressed(nestedFolderKey(key, juce::ModifierKeys::altModifier)); }

    void expectClipsStayInTheirRows(const char* when) {
        EXPECT_TRUE(panel->getTrackListMotionForTest().isRunning()) << when << ": the rows are moving";
        for (const auto& t : doc().getTracks())
            if (t.kind != synth::TrackKind::Folder)
                EXPECT_EQ(drawn(t.id), resting(t.id)) << when << ": " << t.name;
    }
    // Every clip starts where it was drawn, is on its way halfway through, and has landed when the rows have.
    // An undo keeps the clips' own 160 ms; a move key takes the header rows' 140.
    void expectGlideFrom(const std::map<std::int64_t, int>& stood, const char* when,
                         double ms = synth::ui::KeyedRectTween::kMs) {
        int moving = 0;
        for (const auto& [id, y] : stood)
            EXPECT_NEAR(drawn(TrackId{id}).getY(), y, 1) << when << ": " << track(TrackId{id}).name;
        glide().stepForTest(ms * 0.3);
        for (const auto& [id, y] : stood) {
            const int to = resting(TrackId{id}).getY();
            if (std::abs(to - y) < 8)
                continue;
            ++moving;
            EXPECT_GT(drawn(TrackId{id}).getY(), std::min(y, to)) << when;
            EXPECT_LT(drawn(TrackId{id}).getY(), std::max(y, to)) << when;
        }
        EXPECT_GT(moving, 0) << when;
        glide().stepForTest(ms - 5.0); // stepForTest counts from the start, not from the last step
        EXPECT_TRUE(glide().isAnimating()) << when << ": the glide lasts " << ms << " ms";
        glide().stepForTest(ms + 1.0);
        EXPECT_FALSE(glide().isAnimating()) << when << ": the clips land with the rows";
    }
};

} // namespace

// ---- rows that come and go ----

TEST(TimelineClipLaneTrackMoveGlide, UndoingATrackDeleteKeepsTheClipsBelowInTheirRows) {
    ClipRowRig r;
    r.flatten();
    r.edit([&] { r.doc().removeTrack(r.kick); });
    ASSERT_TRUE(r.undo().undo());
    r.expectClipsStayInTheirRows("undo of the delete");
    r.settle();
    ASSERT_TRUE(r.undo().redo());
    r.expectClipsStayInTheirRows("redo of the delete");
}

TEST(TimelineClipLaneTrackMoveGlide, RedoingAGroupOfAFolderKeepsTheClipsInTheirRows) {
    ClipRowRig r;
    r.edit([&] { r.doc().groupTracks({r.song, r.keys}, "all", 1); });
    ASSERT_TRUE(r.undo().undo());
    r.expectClipsStayInTheirRows("undo of the group");
    r.settle();
    ASSERT_TRUE(r.undo().redo());
    r.expectClipsStayInTheirRows("redo of the group");
}

TEST(TimelineClipLaneTrackMoveGlide, AClipMovedInTheSameStepAsARowComesBackStillGlidesSideways) {
    ClipRowRig r;
    r.flatten();
    const int home = r.drawn(r.keys).getX();
    r.edit([&] {
        r.doc().removeTrack(r.kick);
        r.doc().moveClip(r.clips[r.keys.value], 6.0);
    });
    const int away = r.drawn(r.keys).getX();
    ASSERT_GT(away, home);
    ASSERT_TRUE(r.undo().undo());
    EXPECT_EQ(r.drawn(r.keys).getX(), away);
    EXPECT_EQ(r.drawn(r.keys).getY(), r.resting(r.keys).getY());
    r.glide().stepForTest(40.0);
    EXPECT_GT(r.drawn(r.keys).getX(), home);
    EXPECT_LT(r.drawn(r.keys).getX(), away);
}

TEST(TimelineClipLaneTrackMoveGlide, AClipThatLeavesAsARowComesBackShrinksInItsOwnRow) {
    ClipRowRig r;
    r.flatten();
    r.edit([&] {
        r.doc().removeTrack(r.kick);
        r.doc().addClip(r.keys, 8.0, 2.0, "extra");
    });
    ASSERT_TRUE(r.undo().undo());
    const auto& ghosts = r.lane.getEnterExitForTest().ghosts();
    ASSERT_EQ(ghosts.size(), 1u);
    EXPECT_EQ(ghosts[0].rect.getY(), r.resting(r.keys).getY());
    EXPECT_EQ(ghosts[0].row, r.indexOf(r.keys));
}

// ---- rows that change places ----

TEST(TimelineClipLaneTrackMoveGlide, UndoAndRedoOfAReorderOfEqualRowsGlideFromTheOldRows) {
    ClipRowRig r;
    r.flatten();
    r.edit([&] { r.doc().moveTrack(r.kick, 4); });
    auto stood = r.drawnYs();
    ASSERT_TRUE(r.undo().undo());
    r.expectGlideFrom(stood, "undo");
    stood = r.drawnYs();
    ASSERT_TRUE(r.undo().redo());
    r.expectGlideFrom(stood, "redo");
}

// A folder's row is shorter than a track's, so the old row NUMBER is another height in the new order.
TEST(TimelineClipLaneTrackMoveGlide, UndoOfAFolderMoveStartsEveryClipWhereItsRowStood) {
    ClipRowRig r;
    r.edit([&] { r.doc().placeTracks({r.keys, r.lead}, {r.song, r.kit}); });
    r.edit([&] { r.doc().placeTracks({r.kit}, {}); });
    ASSERT_EQ(r.outline(), "song[keys lead bass] kit[kick snare]");
    auto stood = r.drawnYs();
    ASSERT_TRUE(r.undo().undo());
    const auto previewOffset = [&](TrackId id) { return r.glide().offsetFor(-id.value).getY(); };
    EXPECT_NEAR(previewOffset(r.kit), (float)(r.drawn(r.kick).getY() - r.resting(r.kick).getY()), 1.0f)
        << "the folder's own preview moves with the clips it holds";
    EXPECT_FLOAT_EQ(previewOffset(r.song), 0.0f) << "a row that stays has nothing to glide";
    r.expectGlideFrom(stood, "undo");
    stood = r.drawnYs();
    ASSERT_TRUE(r.undo().redo());
    r.expectGlideFrom(stood, "redo");
}

TEST(TimelineClipLaneTrackMoveGlide, TheMoveKeysGlideTheClipsWithTheRows) {
    ClipRowRig r;
    r.panel->focusTrackRow(r.lead);
    const auto stood = r.drawnYs();
    ASSERT_TRUE(r.pressMove(juce::KeyPress::upKey));
    ASSERT_EQ(r.outline(), "song[kit[kick snare] bass] lead keys");
    r.expectGlideFrom(stood, "a flat move", synth::ui::ReorderDragAnimator::kSettleMs);
}

TEST(TimelineClipLaneTrackMoveGlide, TheMoveKeysGlideTheClipsIntoAFolder) {
    ClipRowRig r;
    r.edit([&] { r.doc().placeTracks({r.keys}, {{}, r.song}); });
    ASSERT_EQ(r.outline(), "keys song[kit[kick snare] bass] lead");
    r.panel->focusTrackRow(r.keys);
    const auto stood = r.drawnYs();
    ASSERT_TRUE(r.pressMove(juce::KeyPress::downKey));
    ASSERT_EQ(r.outline(), "song[keys kit[kick snare] bass] lead");
    r.expectGlideFrom(stood, "a track into a folder", synth::ui::ReorderDragAnimator::kSettleMs);
}

TEST(TimelineClipLaneTrackMoveGlide, TheMoveKeysGlideAFoldersClipsPastATrack) {
    ClipRowRig r;
    r.panel->focusTrackRow(r.song);
    const auto stood = r.drawnYs();
    ASSERT_TRUE(r.pressMove(juce::KeyPress::downKey));
    ASSERT_EQ(r.outline(), "keys song[kit[kick snare] bass] lead");
    r.expectGlideFrom(stood, "a folder past a track", synth::ui::ReorderDragAnimator::kSettleMs);
}

TEST(TimelineClipLaneTrackMoveGlide, AMouseDropAndAnyOtherReorderLandTheClipsAtOnce) {
    ClipRowRig r;
    r.drag(r.lead, r.middleOf(r.kit));
    ASSERT_EQ(r.outline(), "song[kit[kick snare lead] bass] keys");
    EXPECT_FALSE(r.glide().isAnimating()) << "a drop";
    r.panel->focusTrackRow(r.keys);
    r.pressMove(juce::KeyPress::downKey); // the end of the list: no edit
    r.doc().placeTracks({r.keys}, {r.kit, {}});
    EXPECT_FALSE(r.glide().isAnimating()) << "a refused key leaves nothing armed for the next edit";
}
