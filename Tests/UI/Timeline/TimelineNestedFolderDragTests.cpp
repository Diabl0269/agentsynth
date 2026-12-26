// TimelineNestedFolderDragTests.cpp: dragging track rows and folders into, out of and between nested folders with real
// mouse events (docs/timeline/track-folders.md#dragging). What the drag shows on the way -- the lit folder, the held
// row's indent -- is always what letting go there does.
#include "NestedFolderRig.h"
#include "UI/Timeline/TrackDropPlan.h"
#include "UI/Timeline/TrackFolderIndent.h"
#include <gtest/gtest.h>

using synth::TrackId;
using Ids = std::vector<TrackId>;

TEST(TimelineNestedFolderDragTests, ATrackDroppedOnAFolderRowGoesInsideItAtTheEnd) {
    NestedFolderRig r;
    ASSERT_EQ(r.outline(), "song[kit[kick snare] bass] keys lead");
    r.drag(r.keys, r.middleOf(r.kit));
    EXPECT_EQ(r.outline(), "song[kit[kick snare keys] bass] lead");
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.outline(), "song[kit[kick snare] bass] keys lead") << "one undo step";
    ASSERT_TRUE(r.mc.getUndoManager().redo());
    EXPECT_EQ(r.outline(), "song[kit[kick snare keys] bass] lead");
}

TEST(TimelineNestedFolderDragTests, AFolderDroppedOnAFolderGoesInsideWithItsTracks) {
    NestedFolderRig r;
    const auto low = r.doc().groupTracks({r.keys, r.lead}, "low", 1);
    r.land();
    r.drag(low, r.middleOf(r.kit));
    EXPECT_EQ(r.outline(), "song[kit[kick snare low[keys lead]] bass]");
}

TEST(TimelineNestedFolderDragTests, ATrackDroppedBetweenTwoRowsOfAnInnerFolderJoinsThatFolder) {
    NestedFolderRig r;
    // Its top edge just past the middle of the snare, so it lands above it.
    r.drag(r.lead, r.middleOf(r.kick) + 12.0f);
    EXPECT_EQ(r.outline(), "song[kit[kick lead snare] bass] keys");
}

TEST(TimelineNestedFolderDragTests, AFolderCannotBeDroppedIntoItself) {
    NestedFolderRig r;
    r.press(r.song);
    for (float y = r.pressY + 8.0f; y < r.middleOf(r.bass); y += 5.0f) {
        r.moveTo(y);
        EXPECT_FALSE(synth::isInsideFolder(r.doc().getTracks(), r.track(r.song), r.preview().drop().folder));
        EXPECT_NE(r.preview().drop().folder, r.kit);
    }
}

// The whole height of the list, one press at a time: whatever is lit and wherever the row is indented to is what the
// document says after letting go at that spot, and there is never more than one lit folder.
TEST(TimelineNestedFolderDragTests, WhatTheDragShowsIsWhatTheDropDoesAtEveryHeight) {
    for (const bool upwards : {true, false}) {
        int spots = 0, inside = 0;
        for (float target = 4.0f; spots < 60; target += 7.0f, ++spots) {
            NestedFolderRig r;
            const auto held = upwards ? r.lead : r.kick;
            const float end = (float)r.row(r.lead).getBottom();
            if (target >= end)
                break;
            r.press(held);
            r.moveTo(r.pressY + (upwards ? -8.0f : 8.0f));
            r.moveTo(target);
            const auto shown = r.preview().drop();
            const auto lit = r.litFolders();
            const int left = r.row(held).getX();
            ASSERT_LE(lit.size(), 1u) << "at " << target;
            ASSERT_EQ(lit.empty() ? TrackId{} : lit.front(), shown.folder) << "at " << target;
            const auto before = r.outline();
            r.release(target);
            r.land();
            EXPECT_EQ(r.track(held).folder, shown.folder) << "at " << target << ": " << r.outline();
            EXPECT_EQ(r.row(held).getX(), left) << "it stays at the indent it was held at, at " << target;
            EXPECT_EQ(r.outline() != before, shown.changes) << "at " << target;
            EXPECT_TRUE(r.litFolders().empty()) << "the light goes out with the drop";
            inside += shown.folder.isValid() ? 1 : 0;
        }
        EXPECT_GT(inside, 5);
    }
}

TEST(TimelineNestedFolderDragTests, EscPutsTheRowsBackAndTheLightOut) {
    NestedFolderRig r;
    const auto before = r.outline();
    const auto bounds = r.row(r.lead).getBounds();
    r.press(r.lead);
    r.moveTo(r.pressY - 8.0f);
    r.moveTo(r.middleOf(r.kit));
    ASSERT_EQ(r.litFolders(), Ids{r.kit});
    EXPECT_GT(r.row(r.lead).getX(), 0);
    ASSERT_TRUE(r.panel->sendEscapeToTrackDragForTest());
    r.release(r.middleOf(r.kit));
    EXPECT_EQ(r.outline(), before);
    EXPECT_TRUE(r.litFolders().empty());
    EXPECT_EQ(r.row(r.lead).getBounds(), bounds);
}

TEST(TimelineNestedFolderDragTests, ASelectionHoldingAFolderAndItsOwnTrackMovesAsOneBlock) {
    NestedFolderRig r;
    r.panel->selectTracks({r.kit, r.snare, r.keys}, r.kit);
    r.press(r.kit);
    r.moveTo(r.pressY + 8.0f);
    r.moveTo(5000.0f);
    r.release(5000.0f);
    r.land();
    EXPECT_EQ(r.outline(), "song[bass] lead kit[kick snare] keys");
}

TEST(TimelineNestedFolderDragTests, ARowDroppedOnACollapsedFolderFoldsAwayAndTheFolderTakesTheCursor) {
    NestedFolderRig r;
    r.panel->toggleFolderCollapsed(r.kit);
    r.land();
    r.panel->focusTrackRow(r.lead);
    r.drag(r.lead, r.middleOf(r.kit));
    EXPECT_EQ(r.outline(), "song[kit[kick snare lead] bass] keys");
    EXPECT_EQ(r.row(r.lead).getHeight(), 0);
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), r.indexOf(r.kit));
}

// ---- the plan alone ----

TEST(TrackDropPlanTests, ADropInItsOwnPlaceChangesNothingAndNamesTheFolderItIsIn) {
    NestedFolderRig r;
    synth::ui::TrackDrag drag;
    drag.rows = synth::trackRowsOf(r.doc().getTracks());
    drag.shown = {r.song, r.kit, r.kick, r.snare, r.bass, r.keys, r.lead};
    drag.carried = {r.snare};
    drag.dragged = 3;
    const auto drop = synth::ui::planTrackDrop(drag, 3, {});
    EXPECT_FALSE(drop.changes);
    EXPECT_EQ(drop.folder, r.kit);
    EXPECT_EQ(drop.depth, 2);
}

TEST(TrackDropPlanTests, TracksInsideACollapsedFolderStayWithItWhenARowLandsBelowIt) {
    NestedFolderRig r;
    synth::ui::TrackDrag drag;
    drag.rows = synth::trackRowsOf(r.doc().getTracks());
    drag.shown = {r.song, r.keys, r.lead}; // song is collapsed
    drag.carried = {r.lead};
    drag.dragged = 2;
    const auto drop = synth::ui::planTrackDrop(drag, 1, {});
    EXPECT_TRUE(drop.changes);
    EXPECT_EQ(drop.order, (Ids{r.song, r.kit, r.kick, r.snare, r.bass, r.lead, r.keys}));
    EXPECT_FALSE(drop.folder.isValid());
}
