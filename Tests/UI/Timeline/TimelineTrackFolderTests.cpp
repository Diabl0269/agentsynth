// TimelineTrackFolderTests.cpp: track folders on the timeline panel (docs/timeline/track-folders.md) -- grouping the
// selected tracks from the row's menu and from Cmd+G, collapsing and expanding with the chevron and the arrow keys
// (the folded rows have no height and the keys step over them), M and S on the folder row, dragging a folder row with
// its tracks, Delete as ungroup, and the one-undo-step rule for every edit. Real hand-built mouse and key events on a
// real panel inside a MainComponent; an off-screen owner lands every glide instantly, so positions are exact.
#include "../Layout/BottomDockActiveTabResetGuard.h"
#include "../MidiRemote/MidiRemoteMockProvider.h"
#include "AppUndoManager.h"
#include "MainComponent/MainComponent.h"
#include "Timeline/TrackFolders.h"
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Mixer/MixerColumnComponent.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <gtest/gtest.h>

using synth::TrackId;
using synth::TrackKind;

namespace {

struct FolderRig {
    BottomDockActiveTabResetGuardMDT resetGuard;
    MainComponent mc{std::make_unique<MidiRemoteMockProvider>()};
    synth::ui::TimelinePanelComponent* panel = nullptr;
    std::vector<TrackId> ids; // the tracks added, top to bottom

    explicit FolderRig(int tracks) {
        mc.setSize(1400, 900);
        mc.newPatchForTest();
        for (int i = 0; i < tracks; ++i)
            mc.simulateAddAudioTrackClick();
        panel = &mc.getTimelinePanel();
        panel->setSize(1400, 700);
        for (const auto& track : doc().getTracks())
            ids.push_back(track.id);
    }

    synth::TimelineDoc& doc() { return mc.getTimelineDoc(); }
    const synth::Track* track(TrackId id) { return doc().getTrack(id); }
    synth::ui::TimelineTrackHeaderComponent* row(int index) { return panel->getTrackHeaderAt(index); }
    std::vector<TrackId> order() {
        std::vector<TrackId> out;
        for (const auto& t : doc().getTracks())
            out.push_back(t.id);
        return out;
    }
    TrackId folderId() {
        for (const auto& t : doc().getTracks())
            if (t.kind == TrackKind::Folder)
                return t.id;
        return {};
    }
    // Selects the given tracks and presses the Group chord on the row that holds the keyboard.
    bool groupWithKey(const std::vector<TrackId>& picked) {
        panel->selectTracks(picked, picked.front());
        return panel->keyPressed(juce::KeyPress('g', juce::ModifierKeys::commandModifier, 0));
    }
};

juce::KeyPress plain(int key) { return juce::KeyPress(key, juce::ModifierKeys::noModifiers, 0); }

} // namespace

TEST(TimelineTrackFolderTests, CmdGGroupsTheSelectedTracksInOneUndoStepAndFocusesTheFolder) {
    FolderRig r(4);
    ASSERT_TRUE(r.groupWithKey({r.ids[1], r.ids[2]}));
    const auto folder = r.folderId();
    ASSERT_TRUE(folder.isValid());
    EXPECT_EQ(r.order(), (std::vector<TrackId>{r.ids[0], folder, r.ids[1], r.ids[2], r.ids[3]}));
    EXPECT_EQ(r.track(r.ids[1])->folder, folder);
    EXPECT_EQ(r.track(r.ids[3])->folder, TrackId{});
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), 1) << "the keyboard cursor lands on the new folder row";

    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.order(), r.ids) << "one undo step takes the whole group back";
    EXPECT_FALSE(r.folderId().isValid());
}

TEST(TimelineTrackFolderTests, TheRowMenuOffersGroupAndRoutesItThroughTheSelection) {
    FolderRig r(3);
    r.panel->selectTracks({r.ids[0], r.ids[1]}, r.ids[0]);
    auto* header = r.row(0);
    const auto menu = header->buildContextMenu();
    juce::PopupMenu::MenuItemIterator it(menu, true);
    int groupId = 0;
    while (it.next())
        if (it.getItem().text == "Group Tracks into Folder")
            groupId = it.getItem().itemID;
    ASSERT_NE(groupId, 0);
    header->applyContextMenuChoice(groupId);
    EXPECT_TRUE(r.folderId().isValid());
    EXPECT_EQ(r.track(r.ids[0])->folder, r.folderId());
    EXPECT_EQ(r.track(r.ids[1])->folder, r.folderId());
}

TEST(TimelineTrackFolderTests, TheChevronCollapsesAndExpandsAndTheFoldedRowsHaveNoHeight) {
    FolderRig r(3);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    const auto folder = r.folderId();
    const int folderRowHeight = r.row(0)->getHeight();
    const int trackRowY = r.row(3)->getY();

    r.row(0)->getFoldArrow().onClick(); // the chevron's real click path: the header asks the panel, the panel the doc
    r.panel->getFolderFoldForTest().landForTest();
    EXPECT_TRUE(r.track(folder)->collapsed);
    EXPECT_EQ(r.row(1)->getHeight(), 0) << "a folded-away member has no row";
    EXPECT_FALSE(r.row(1)->isVisible());
    EXPECT_EQ(r.row(3)->getY(), r.row(0)->getY() + folderRowHeight) << "the track below slides up under the folder";
    EXPECT_LT(r.row(3)->getY(), trackRowY);

    r.row(0)->getFoldArrow().onClick();
    r.panel->getFolderFoldForTest().landForTest();
    EXPECT_FALSE(r.track(folder)->collapsed);
    EXPECT_GT(r.row(1)->getHeight(), 0);
    EXPECT_TRUE(r.row(1)->isVisible());
    EXPECT_EQ(r.row(3)->getY(), trackRowY);
}

TEST(TimelineTrackFolderTests, CollapseIsOneUndoStepAndUndoOpensTheRowsAgain) {
    FolderRig r(2);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    r.panel->toggleFolderCollapsed(r.folderId());
    r.panel->getFolderFoldForTest().landForTest();
    ASSERT_EQ(r.row(1)->getHeight(), 0);

    ASSERT_TRUE(r.mc.getUndoManager().undo());
    r.panel->getFolderFoldForTest().landForTest();
    EXPECT_FALSE(r.track(r.folderId())->collapsed);
    EXPECT_GT(r.row(1)->getHeight(), 0);
    ASSERT_TRUE(r.mc.getUndoManager().redo());
    r.panel->getFolderFoldForTest().landForTest();
    EXPECT_TRUE(r.track(r.folderId())->collapsed);
    EXPECT_EQ(r.row(1)->getHeight(), 0);
}

TEST(TimelineTrackFolderTests, LeftAndRightCollapseAndExpandAFocusedFolderRow) {
    FolderRig r(2);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    const auto folder = r.folderId();
    ASSERT_EQ(r.panel->getFocusedTrackIndexForTest(), 0);

    EXPECT_TRUE(r.panel->keyPressed(plain(juce::KeyPress::leftKey)));
    EXPECT_TRUE(r.track(folder)->collapsed);
    EXPECT_FALSE(r.panel->keyPressed(plain(juce::KeyPress::leftKey))) << "already collapsed: nothing to do";
    EXPECT_TRUE(r.panel->keyPressed(plain(juce::KeyPress::rightKey)));
    EXPECT_FALSE(r.track(folder)->collapsed);
}

TEST(TimelineTrackFolderTests, LeftOnAMemberGoesToItsFolder) {
    FolderRig r(2);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    r.panel->focusTrackRow(r.ids[1]);
    ASSERT_EQ(r.panel->getFocusedTrackIndexForTest(), 2);
    EXPECT_TRUE(r.panel->keyPressed(plain(juce::KeyPress::leftKey)));
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), 0);
}

TEST(TimelineTrackFolderTests, UpAndDownStepOverFoldedAwayRowsAndCollapsingMovesTheCursorToTheFolder) {
    FolderRig r(3);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]})); // F a b c
    r.panel->focusTrackRow(r.ids[1]);                  // the cursor is on a member...
    r.panel->toggleFolderCollapsed(r.folderId());
    r.panel->getFolderFoldForTest().landForTest();
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), 0) << "...which folded away: the folder takes the cursor";

    r.panel->selectAdjacentTrack(1);
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), 3) << "Down steps over the two folded rows onto the next track";
    r.panel->selectAdjacentTrack(-1);
    EXPECT_EQ(r.panel->getFocusedTrackIndexForTest(), 0) << "and Up steps back over them";
}

TEST(TimelineTrackFolderTests, MAndSOnTheFolderRowMuteAndSoloItsMembersAndTheMembersShowByFolder) {
    FolderRig r(3);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    const auto folder = r.folderId();

    r.row(0)->getMuteButton().onClick();
    EXPECT_TRUE(r.track(folder)->muted);
    EXPECT_FALSE(r.track(r.ids[0])->muted) << "the members' own M is untouched";
    EXPECT_TRUE(synth::isMutedWithFolder(r.doc(), *r.track(r.ids[0])));
    EXPECT_TRUE(r.row(1)->getMuteButton().getToggleState()) << "a member shows muted by its folder";
    EXPECT_TRUE(r.row(1)->getMuteButton().getTooltip().contains(r.track(folder)->name))
        << r.row(1)->getMuteButton().getTooltip();
    EXPECT_FALSE(r.row(3)->getMuteButton().getToggleState()) << "a track outside the folder is unaffected";

    r.row(0)->getMuteButton().onClick();
    EXPECT_FALSE(r.row(1)->getMuteButton().getToggleState());
    r.row(0)->getSoloButton().onClick();
    EXPECT_TRUE(r.track(folder)->soloed);
    EXPECT_TRUE(synth::isSoloedWithFolder(r.doc(), *r.track(r.ids[1])));
}

TEST(TimelineTrackFolderTests, DeletingAFolderRowUngroupsItAndKeepsItsTracks) {
    FolderRig r(2);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    const auto folder = r.folderId();
    EXPECT_TRUE(r.row(0)->keyPressed(juce::KeyPress(juce::KeyPress::deleteKey, juce::ModifierKeys::noModifiers, 0)));
    EXPECT_EQ(r.track(folder), nullptr);
    EXPECT_EQ(r.order(), r.ids) << "the tracks stay where they were";
    EXPECT_FALSE(r.track(r.ids[0])->folder.isValid());
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_TRUE(r.folderId().isValid()) << "undo brings the folder back with its tracks";
    EXPECT_EQ(r.track(r.ids[0])->folder, r.folderId());
}

TEST(TimelineTrackFolderTests, CmdShiftGUngroupsFromAMemberRowToo) {
    FolderRig r(2);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    r.panel->focusTrackRow(r.ids[0]);
    EXPECT_TRUE(r.panel->keyPressed(
        juce::KeyPress('g', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_FALSE(r.folderId().isValid());
}

TEST(TimelineTrackFolderTests, ADraggedFolderRowMovesWithItsTracksInOneUndoStep) {
    FolderRig r(3);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]})); // F a b c
    const auto folder = r.folderId();
    r.panel->toggleFolderCollapsed(folder); // the block is one row
    r.panel->getFolderFoldForTest().landForTest();
    auto* row = r.row(0);
    auto& list = r.panel->getTrackHeaderListForTest();
    const int pressY = row->getY() + 8;
    const int rowHeight = r.row(3)->getHeight();
    const auto local = [&](int y) { return row->getLocalPoint(&list, juce::Point<float>(3.0f, (float)y)); };
    row->mouseDown(makeClickEvent(*row, local(pressY)));
    row->mouseDrag(makeDragEvent(*row, local(pressY + rowHeight + 6), local(pressY)));
    row->mouseDrag(makeDragEvent(*row, local(pressY + rowHeight + 20), local(pressY)));
    row->mouseUp(makeClickEvent(*row, local(pressY + rowHeight + 20)));

    EXPECT_EQ(r.order(), (std::vector<TrackId>{r.ids[2], folder, r.ids[0], r.ids[1]}))
        << "the folder row and its folded tracks land after the track it was dragged past";
    EXPECT_EQ(r.track(r.ids[0])->folder, folder);
    ASSERT_TRUE(r.mc.getUndoManager().undo());
    EXPECT_EQ(r.order(), (std::vector<TrackId>{folder, r.ids[0], r.ids[1], r.ids[2]}));
}

TEST(TimelineTrackFolderTests, ATrackDraggedOutOfAFolderLeavesIt) {
    FolderRig r(3);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]})); // F a b c
    const auto folder = r.folderId();
    auto* row = r.row(2); // b, the last member
    auto& list = r.panel->getTrackHeaderListForTest();
    const int pressY = row->getY() + 8;
    const int rowHeight = row->getHeight();
    const auto local = [&](int y) { return row->getLocalPoint(&list, juce::Point<float>(3.0f, (float)y)); };
    row->mouseDown(makeClickEvent(*row, local(pressY)));
    row->mouseDrag(makeDragEvent(*row, local(pressY + rowHeight + 6), local(pressY)));
    row->mouseDrag(makeDragEvent(*row, local(pressY + rowHeight + 20), local(pressY)));
    row->mouseUp(makeClickEvent(*row, local(pressY + rowHeight + 20)));

    EXPECT_EQ(r.order(), (std::vector<TrackId>{folder, r.ids[0], r.ids[2], r.ids[1]}));
    EXPECT_FALSE(r.track(r.ids[1])->folder.isValid()) << "dropped below the block: top level";
    EXPECT_EQ(r.track(r.ids[0])->folder, folder);
}

TEST(TimelineTrackFolderTests, TheFolderRowIsATreeItemForAScreenReaderAndTheChevronSaysWhatItDoes) {
    FolderRig r(2);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    auto* row = r.row(0);
    const auto name = r.track(r.folderId())->name;
    EXPECT_EQ(row->getTitle(), name + " folder");
    EXPECT_EQ(row->getFoldArrow().getTitle(), "Collapse " + name);
    EXPECT_TRUE(row->getMuteButton().getTooltip().isNotEmpty());
    EXPECT_TRUE(row->getSoloButton().getTooltip().isNotEmpty());
    auto handler = row->createAccessibilityHandler(); // an off-screen row has none attached
    ASSERT_NE(handler, nullptr);
    EXPECT_TRUE(handler->getCurrentState().isExpandable());
    EXPECT_TRUE(handler->getCurrentState().isExpanded());

    r.panel->toggleFolderCollapsed(r.folderId());
    row = r.row(0);
    EXPECT_EQ(row->getFoldArrow().getTitle(), "Expand " + name);
    EXPECT_TRUE(row->createAccessibilityHandler()->getCurrentState().isCollapsed());
}

TEST(TimelineTrackFolderTests, AFolderRowHasNoArmAndNoDuplicate) {
    FolderRig r(2);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    auto* row = r.row(0);
    EXPECT_FALSE(row->keyPressed(juce::KeyPress('d', juce::ModifierKeys::commandModifier, 0)));
    row->keyPressed(plain('r'));
    EXPECT_FALSE(r.track(r.folderId())->armed);
    const auto menu = row->buildContextMenu();
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next())
        EXPECT_NE(it.getItem().text, "Duplicate Track");
}

TEST(TimelineTrackFolderTests, TheMixerStripsOfAMutedFolderShowTheSameByFolderLookAsTheRows) {
    FolderRig r(3);
    ASSERT_TRUE(r.groupWithKey({r.ids[0], r.ids[1]}));
    auto& mixer = r.mc.getBottomDock().getMixerPanel();
    mixer.setSize(1400, 300);
    mixer.rebuild();
    const auto litStrips = [&mixer] {
        int lit = 0;
        for (int i = 0; i < mixer.getColumnCount(); ++i)
            if (auto* column = mixer.getStripColumnForTest(i); column != nullptr)
                lit += column->getMuteButtonForTest().getToggleState() ? 1 : 0;
        return lit;
    };
    ASSERT_EQ(litStrips(), 0);

    r.row(0)->getMuteButton().onClick(); // mute the folder
    mixer.rebuild();
    EXPECT_EQ(litStrips(), 2)
        << "the two channels the folder's tracks play into show muted; the third track's does not";
    r.row(0)->getMuteButton().onClick();
    mixer.rebuild();
    EXPECT_EQ(litStrips(), 0);
}
