// TimelineNestedFolderTests.cpp: folders inside folders on the timeline panel (docs/timeline/track-folders.md): what a
// collapse hides, the ringed M, the indent and how it gives way to the name, and every folder key at every depth.
#include "NestedFolderRig.h"
#include "UI/Timeline/TrackFolderIndent.h"
#include <gtest/gtest.h>

using synth::TrackId;
using Ids = std::vector<TrackId>;

TEST(TimelineNestedFolderTests, CollapsingTheOuterFolderHidesEveryRowAndReopeningKeepsTheInnerOnesState) {
    NestedFolderRig r;
    r.panel->toggleFolderCollapsed(r.kit);
    r.land();
    EXPECT_EQ(r.row(r.kick).getHeight(), 0);
    EXPECT_GT(r.row(r.bass).getHeight(), 0);

    r.panel->toggleFolderCollapsed(r.song);
    r.land();
    for (const auto id : {r.kit, r.kick, r.snare, r.bass}) {
        EXPECT_EQ(r.row(id).getHeight(), 0);
        EXPECT_FALSE(r.row(id).isVisible());
    }
    EXPECT_EQ(r.row(r.keys).getY(), r.row(r.song).getBottom());

    r.panel->toggleFolderCollapsed(r.song);
    r.land();
    EXPECT_GT(r.row(r.kit).getHeight(), 0);
    EXPECT_GT(r.row(r.bass).getHeight(), 0);
    EXPECT_EQ(r.row(r.kick).getHeight(), 0) << "the inner folder is still collapsed";
    EXPECT_TRUE(r.track(r.kit).collapsed);
}

TEST(TimelineNestedFolderTests, EveryRowMovesTogetherHalfWayThroughAFold) {
    NestedFolderRig r;
    const int full = r.row(r.kick).getHeight();
    auto& fold = r.panel->getFolderFoldForTest();
    r.panel->toggleFolderCollapsed(r.song);
    fold.stepForTest(1.0f);
    EXPECT_EQ(r.row(r.kick).getHeight(), 0);
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    r.land();
    EXPECT_EQ(r.row(r.kick).getHeight(), full) << "undo opens the rows again";
}

TEST(TimelineNestedFolderTests, MutingTheOuterFolderRingsEveryMInside) {
    NestedFolderRig r;
    r.row(r.song).getMuteButton().triggerClick();
    r.doc().setTrackMuted(r.song, true);
    for (const auto id : {r.kit, r.kick, r.snare, r.bass}) {
        EXPECT_TRUE(r.row(id).getMuteButton().getTooltip().contains("song")) << r.track(id).name;
        EXPECT_FALSE(r.track(id).muted) << "its own mute stays off";
    }
    EXPECT_FALSE(r.row(r.keys).getMuteButton().getTooltip().contains("song"));
    r.doc().setTrackMuted(r.song, false);
    EXPECT_FALSE(r.row(r.kick).getMuteButton().getTooltip().contains("song"));
}

TEST(TimelineNestedFolderTests, EachLevelStartsFurtherInAndTheColumnStaysFull) {
    NestedFolderRig r;
    const int width = r.row(r.keys).getWidth();
    EXPECT_EQ(r.row(r.keys).getX(), 0);
    EXPECT_EQ(r.row(r.song).getX(), 0);
    EXPECT_GT(r.row(r.kit).getX(), 0);
    EXPECT_EQ(r.row(r.bass).getX(), r.row(r.kit).getX());
    EXPECT_GT(r.row(r.kick).getX(), r.row(r.kit).getX());
    for (const auto id : {r.kit, r.kick, r.bass})
        EXPECT_EQ(r.row(id).getRight(), width);
    EXPECT_EQ(r.row(r.kick).getDescription(), "In folder kit");
    EXPECT_EQ(r.row(r.kit).getDescription(), "In folder song");
    EXPECT_EQ(r.row(r.keys).getDescription(), "");
}

TEST(TimelineNestedFolderTests, TheDeepestNameIsNoShorterThanATopLevelOneInTheNarrowestColumn) {
    NestedFolderRig r;
    r.panel->setTrackHeaderWidth(1, false); // clamped to the narrowest
    TrackId inner = r.kick;
    for (int i = 0; i < 6; ++i)
        inner = r.doc().groupTracks({inner}, "deeper", 1);
    r.land();
    const auto& row = r.row(r.kick);
    EXPECT_EQ(row.getX(), synth::ui::folderIndentPx(99.0f, row.getRight())) << "deeper levels share the last indent";
    // The indent takes the kind badge's room there, so the name of a track keeps all it has at the top level.
    EXPECT_GE(r.row(r.kick).getNameLabel().getWidth(), r.row(r.keys).getNameLabel().getWidth());
    EXPECT_GE(r.row(inner).getNameLabel().getWidth(), 40);
}

TEST(TimelineNestedFolderTests, TheMoveKeysTakeARowThroughEachLevelAndBack) {
    NestedFolderRig r;
    r.panel->focusTrackRow(r.snare);
    const auto down = nestedFolderKey(juce::KeyPress::downKey, juce::ModifierKeys::altModifier);
    const auto up = nestedFolderKey(juce::KeyPress::upKey, juce::ModifierKeys::altModifier);
    const std::vector<std::string> steps{
        "song[kit[kick snare] bass] keys lead", "song[kit[kick] snare bass] keys lead",
        "song[kit[kick] bass snare] keys lead", "song[kit[kick] bass] snare keys lead",
        "song[kit[kick] bass] keys snare lead", "song[kit[kick] bass] keys lead snare"};
    for (size_t i = 1; i < steps.size(); ++i) {
        ASSERT_TRUE(r.panel->keyPressed(down));
        EXPECT_EQ(r.outline(), steps[i]);
        EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), r.indexOf(r.snare)) << "the keyboard stays on the row";
    }
    EXPECT_TRUE(r.panel->keyPressed(down)) << "used up at the end, not passed on";
    EXPECT_EQ(r.outline(), steps.back());
    for (size_t i = steps.size() - 1; i-- > 0;) {
        ASSERT_TRUE(r.panel->keyPressed(up));
        EXPECT_EQ(r.outline(), steps[i]) << "Up undoes Down";
    }
    for (size_t i = 0; i < 10; ++i)
        r.mc.getUndoManager().undo();
    EXPECT_EQ(r.outline(), steps[0]);
}

TEST(TimelineNestedFolderTests, TheMoveKeysTakeAFolderWithAllItHolds) {
    NestedFolderRig r;
    r.panel->focusTrackRow(r.kit);
    ASSERT_TRUE(r.panel->keyPressed(nestedFolderKey(juce::KeyPress::downKey, juce::ModifierKeys::altModifier)));
    EXPECT_EQ(r.outline(), "song[bass kit[kick snare]] keys lead");
    ASSERT_TRUE(r.panel->keyPressed(nestedFolderKey(juce::KeyPress::downKey, juce::ModifierKeys::altModifier)));
    EXPECT_EQ(r.outline(), "song[bass] kit[kick snare] keys lead");
}

TEST(TimelineNestedFolderTests, LeftClosesAFolderThenGoesToTheOneAroundIt) {
    NestedFolderRig r;
    const auto left = nestedFolderKey(juce::KeyPress::leftKey);
    r.panel->focusTrackRow(r.kick);
    ASSERT_TRUE(r.panel->keyPressed(left));
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), r.indexOf(r.kit));
    ASSERT_TRUE(r.panel->keyPressed(left));
    EXPECT_TRUE(r.track(r.kit).collapsed);
    ASSERT_TRUE(r.panel->keyPressed(left));
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), r.indexOf(r.song));
    ASSERT_TRUE(r.panel->keyPressed(left));
    EXPECT_TRUE(r.track(r.song).collapsed);
}

TEST(TimelineNestedFolderTests, CmdGOnAFolderRowGroupsItWithTheRestOfTheSelection) {
    NestedFolderRig r;
    r.panel->selectTracks({r.kit, r.bass}, r.kit);
    ASSERT_TRUE(r.panel->keyPressed(nestedFolderKey('g', juce::ModifierKeys::commandModifier)));
    const auto made = r.track(r.kit).folder;
    ASSERT_NE(made, r.song);
    EXPECT_EQ(r.track(r.bass).folder, made);
    EXPECT_EQ(r.track(made).folder, r.song);
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), r.indexOf(made));
    ASSERT_TRUE(r.panel->keyPressed(
        nestedFolderKey('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier)));
    EXPECT_EQ(r.outline(), "song[kit[kick snare] bass] keys lead") << "ungrouped into the folder that held it";
}

TEST(TimelineNestedFolderTests, AFolderRowsMenuOffersGroup) {
    NestedFolderRig r;
    const auto menu = r.row(r.kit).buildContextMenu();
    juce::StringArray items;
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next())
        items.add(it.getItem().text);
    EXPECT_TRUE(items.contains("Group Tracks into Folder"));
    EXPECT_TRUE(items.contains("Ungroup Folder"));
}

TEST(TimelineNestedFolderTests, DeletingAnInnerFolderRowLeavesItsTracksInTheOuterOne) {
    NestedFolderRig r;
    EXPECT_TRUE(r.row(r.kit).keyPressed(nestedFolderKey(juce::KeyPress::deleteKey)));
    EXPECT_EQ(r.outline(), "song[kick snare bass] keys lead");
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.outline(), "song[kit[kick snare] bass] keys lead");
}
