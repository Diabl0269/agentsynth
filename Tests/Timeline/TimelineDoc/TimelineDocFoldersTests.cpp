// TimelineDoc track-folder tests: grouping, ungrouping, collapse, membership after a reorder, the one-step undo shape,
// the saved form and an old file that knows nothing of folders (docs/timeline/track-folders.md).

#include "Timeline/TimelineSnapshot.h"
#include "Timeline/TrackFolders.h"
#include "TimelineDocTestHelpers.h"

namespace {
std::vector<std::int64_t> order(const TimelineDoc& doc) {
    std::vector<std::int64_t> ids;
    for (const auto& t : doc.getTracks())
        ids.push_back(t.id.value);
    return ids;
}
} // namespace

class TimelineDocFolderTest : public TimelineDocTest {
protected:
    TrackId a, b, c, d;
    void SetUp() override {
        TimelineDocTest::SetUp();
        a = doc.addTrack(TrackKind::Midi, "Kick");
        b = doc.addTrack(TrackKind::Midi, "Snare");
        c = doc.addTrack(TrackKind::Audio, "Hats");
        d = doc.addTrack(TrackKind::Midi, "Bass");
    }
    const Track& at(int i) const { return doc.getTracks()[static_cast<size_t>(i)]; }
};

TEST_F(TimelineDocFolderTest, GroupMakesAFolderRowAboveItsMembersInOneStep) {
    const int before = listener.calls;
    const auto folder = doc.groupTracks({a, b, c}, "Drums", 0xff3366aa);
    ASSERT_TRUE(folder.isValid());
    EXPECT_EQ(listener.calls, before + 1) << "one mutation, so one undo step";
    ASSERT_EQ(doc.getTracks().size(), 5u);
    EXPECT_EQ(at(0).id, folder);
    EXPECT_EQ(at(0).kind, TrackKind::Folder);
    EXPECT_EQ(at(0).name, "Drums");
    EXPECT_EQ(order(doc), (std::vector<std::int64_t>{folder.value, a.value, b.value, c.value, d.value}));
    for (int i = 1; i <= 3; ++i)
        EXPECT_EQ(at(i).folder, folder);
    EXPECT_FALSE(at(4).folder.isValid());
}

TEST_F(TimelineDocFolderTest, GroupPullsASeparatedSelectionTogetherAtTheFirstMember) {
    const auto folder = doc.groupTracks({d, b}, "Pair", 0xff112233);
    ASSERT_TRUE(folder.isValid());
    // The row takes the place of the first selected track in document order (Snare); Snare and Bass follow it.
    EXPECT_EQ(order(doc), (std::vector<std::int64_t>{a.value, folder.value, b.value, d.value, c.value}));
    EXPECT_EQ(doc.getTrack(d)->folder, folder);
    EXPECT_FALSE(doc.getTrack(c)->folder.isValid());
}

TEST_F(TimelineDocFolderTest, GroupRefusesFoldersAutomationAndTracksAlreadyInAFolder) {
    const auto first = doc.groupTracks({a, b}, "One", 1);
    ASSERT_TRUE(first.isValid());
    EXPECT_FALSE(doc.groupTracks({first}, "Nested", 1).isValid()) << "a folder is never a member";
    EXPECT_FALSE(doc.groupTracks({a}, "Again", 1).isValid()) << "a track in a folder is not re-grouped";
    const auto mixed = doc.groupTracks({a, c}, "Mixed", 1);
    ASSERT_TRUE(mixed.isValid());
    EXPECT_EQ(doc.getTrack(a)->folder, first) << "a track already in a folder stays in it";
    EXPECT_EQ(doc.getTrack(c)->folder, mixed);
}

TEST_F(TimelineDocFolderTest, UngroupRemovesTheRowAndFreesTheMembersInOneStep) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1);
    const int before = listener.calls;
    ASSERT_TRUE(doc.ungroupFolder(folder));
    EXPECT_EQ(listener.calls, before + 1);
    EXPECT_EQ(order(doc), (std::vector<std::int64_t>{a.value, b.value, c.value, d.value}));
    EXPECT_FALSE(doc.getTrack(a)->folder.isValid());
    EXPECT_FALSE(doc.ungroupFolder(a)) << "a plain track is not a folder";
}

TEST_F(TimelineDocFolderTest, CollapseIsOneMutationAndHidesTheMembers) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1);
    const int before = listener.calls;
    ASSERT_TRUE(doc.setFolderCollapsed(folder, true));
    EXPECT_EQ(listener.calls, before + 1);
    EXPECT_TRUE(synth::isHiddenByFolder(doc, *doc.getTrack(a)));
    EXPECT_FALSE(synth::isHiddenByFolder(doc, *doc.getTrack(c)));
    ASSERT_TRUE(doc.setFolderCollapsed(folder, true)) << "already there: accepted";
    EXPECT_EQ(listener.calls, before + 1) << "and no second notification";
    EXPECT_FALSE(doc.setFolderCollapsed(a, true)) << "only a folder collapses";
}

TEST_F(TimelineDocFolderTest, FolderRowsHoldNoClipsOrLanes) {
    const auto folder = doc.groupTracks({a}, "Drums", 1);
    EXPECT_FALSE(doc.addClip(folder, 0.0, 4.0, "x").isValid());
    EXPECT_FALSE(doc.addLane(folder, "uuid", "p", makeRange(0, 1, 0)).isValid());
}

TEST_F(TimelineDocFolderTest, MovingAFolderMovesItsWholeBlock) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1);
    ASSERT_TRUE(doc.moveTrack(folder, 3));
    EXPECT_EQ(order(doc), (std::vector<std::int64_t>{c.value, d.value, folder.value, a.value, b.value}));
    EXPECT_EQ(doc.getTrack(a)->folder, folder);
    ASSERT_TRUE(doc.moveTrack(folder, 0));
    EXPECT_EQ(order(doc), (std::vector<std::int64_t>{folder.value, a.value, b.value, c.value, d.value}));
}

TEST_F(TimelineDocFolderTest, ATrackDroppedInsideTheBlockJoinsAndOutsideLeaves) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1); // F a b c d
    ASSERT_TRUE(doc.moveTrack(d, 2));                        // F a d b c: strictly inside
    EXPECT_EQ(doc.getTrack(d)->folder, folder);
    ASSERT_TRUE(doc.moveTrack(a, 4)); // F d b c a: below the block
    EXPECT_FALSE(doc.getTrack(a)->folder.isValid());
    EXPECT_EQ(doc.getTrack(d)->folder, folder);
    EXPECT_EQ(doc.getTrack(b)->folder, folder);
    EXPECT_FALSE(doc.getTrack(c)->folder.isValid()) << "dropped under the last member: out";
    ASSERT_TRUE(doc.moveTrack(c, 1)); // F c d b a: right under the row, above a member
    EXPECT_EQ(doc.getTrack(c)->folder, folder);
}

TEST_F(TimelineDocFolderTest, AFolderDroppedInsideAnotherFolderIsRefused) {
    const auto first = doc.groupTracks({a, b}, "One", 1);  // F1 a b c d
    const auto second = doc.groupTracks({c, d}, "Two", 1); // F1 a b F2 c d
    const auto before = order(doc);
    EXPECT_FALSE(doc.moveTrack(second, 2)); // between a and b
    EXPECT_EQ(order(doc), before);
    EXPECT_FALSE(doc.setTrackOrder({first, a, second, c, d, b}));
    EXPECT_EQ(order(doc), before);
}

TEST_F(TimelineDocFolderTest, SetTrackOrderIsOneStepAndSettlesMembership) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1);
    const int before = listener.calls;
    ASSERT_TRUE(doc.setTrackOrder({c, d, folder, a, b}));
    EXPECT_EQ(listener.calls, before + 1);
    EXPECT_EQ(doc.getTrack(a)->folder, folder);
    EXPECT_FALSE(doc.setTrackOrder({c, d, folder, a})) << "not a permutation";
    EXPECT_FALSE(doc.setTrackOrder({c, c, d, folder, a, b}));
}

TEST_F(TimelineDocFolderTest, MuteAndSoloOfTheFolderReachTheMembers) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1);
    ASSERT_TRUE(doc.setTrackMuted(folder, true));
    EXPECT_TRUE(synth::isMutedWithFolder(doc, *doc.getTrack(a)));
    EXPECT_TRUE(synth::isMutedByFolderOnly(doc, *doc.getTrack(a)));
    EXPECT_FALSE(synth::isMutedWithFolder(doc, *doc.getTrack(c)));
    ASSERT_TRUE(doc.setTrackMuted(a, true));
    EXPECT_FALSE(synth::isMutedByFolderOnly(doc, *doc.getTrack(a))) << "its own button is on too";
    ASSERT_TRUE(doc.setTrackSoloed(folder, true));
    EXPECT_TRUE(synth::isSoloedWithFolder(doc, *doc.getTrack(b)));
    EXPECT_FALSE(synth::isSoloedWithFolder(doc, *doc.getTrack(d)));
}

TEST_F(TimelineDocFolderTest, SnapshotCarriesTheFolderStateOnMembersAndSkipsTheRow) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1);
    ASSERT_TRUE(doc.setTrackMuted(folder, true));
    ASSERT_TRUE(doc.setTrackSoloed(folder, true));
    const auto snapshot = synth::TimelineSnapshot::buildFrom(doc);
    ASSERT_EQ(snapshot->tracks.size(), 4u) << "the folder row plays nothing";
    for (const auto& info : snapshot->tracks) {
        EXPECT_NE(info.trackId, folder.value);
        const bool member = info.trackId == a.value || info.trackId == b.value;
        EXPECT_EQ(info.muted, member) << info.trackId;
        EXPECT_EQ(info.soloed, member) << info.trackId;
    }
    EXPECT_TRUE(snapshot->anySoloed) << "a soloed folder gates every track outside it";
}

TEST_F(TimelineDocFolderTest, SaveAndLoadKeepFolders) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 0xff3366aa);
    doc.setFolderCollapsed(folder, true);
    doc.setTrackMuted(folder, true);
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(doc.toVar()));
    EXPECT_EQ(dump(loaded), dump(doc));
    const auto* row = loaded.getTrack(folder);
    ASSERT_NE(row, nullptr);
    EXPECT_EQ(row->kind, TrackKind::Folder);
    EXPECT_TRUE(row->collapsed);
    EXPECT_TRUE(row->muted);
    EXPECT_EQ(loaded.getTrack(a)->folder, folder);
}

// The load path: a project saved before folders existed has none of the keys, and a hand-edited or damaged one can name
// a folder that is gone or sits elsewhere. All of them open.
TEST_F(TimelineDocFolderTest, AnOldFileLoadsUnchangedAndABadReferenceLoadsAsTopLevel) {
    auto json = juce::JSON::parse(juce::JSON::toString(doc.toVar()));
    TimelineDoc old;
    ASSERT_TRUE(old.fromVar(json));
    EXPECT_EQ(dump(old), dump(doc)) << "no folder keys were written, none are needed";
    for (const auto& t : old.getTracks()) {
        EXPECT_FALSE(t.folder.isValid());
        EXPECT_FALSE(t.collapsed);
    }

    auto* tracks = json.getProperty("tracks", {}).getArray();
    ASSERT_NE(tracks, nullptr);
    tracks->getReference(1).getDynamicObject()->setProperty("folder", 999); // names no track
    tracks->getReference(2).getDynamicObject()->setProperty("folder",
                                                            static_cast<juce::int64>(a.value)); // not a folder row
    tracks->getReference(3).getDynamicObject()->setProperty("collapsed", true); // meaningless off a folder
    TimelineDoc damaged;
    ASSERT_TRUE(damaged.fromVar(json));
    for (const auto& t : damaged.getTracks()) {
        EXPECT_FALSE(t.folder.isValid()) << t.name;
        EXPECT_FALSE(t.collapsed) << t.name;
    }
}

TEST_F(TimelineDocFolderTest, AMemberAfterAGapIsHealedIntoTheBlock) {
    const auto folder = doc.groupTracks({a, b}, "Drums", 1); // F a b c d
    auto json = juce::JSON::parse(juce::JSON::toString(doc.toVar()));
    auto* tracks = json.getProperty("tracks", {}).getArray();
    ASSERT_NE(tracks, nullptr);
    tracks->getReference(4).getDynamicObject()->setProperty("folder", static_cast<juce::int64>(folder.value)); // d
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(json));
    EXPECT_EQ(loaded.getTrack(a)->folder, folder);
    // c sits between the block and d, who names the folder: the gap closes, so the block stays contiguous.
    EXPECT_EQ(loaded.getTrack(c)->folder, folder);
    EXPECT_EQ(loaded.getTrack(d)->folder, folder);
}
