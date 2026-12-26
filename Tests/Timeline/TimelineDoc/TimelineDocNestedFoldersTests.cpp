// TimelineDoc nested track-folder tests: folders inside folders, three levels deep, through every edit that moves,
// makes or removes a row, the drop rule, the saved form, damaged files, and the audio state that reaches a track
// through every folder around it (docs/timeline/track-folders.md).

#include "Timeline/TimelineSnapshot.h"
#include "Timeline/TrackFolders.h"
#include "TimelineDocTestHelpers.h"

#include <algorithm>
#include <random>

namespace {
using synth::TrackSpot;

// The list as an indented outline, "song[kit[kick snare] bass] keys": what holds what, and in which order.
std::string outline(const TimelineDoc& doc) {
    std::string text;
    std::vector<TrackId> open;
    const auto closeTo = [&](TrackId parent) {
        while (!open.empty() && !(open.back() == parent)) {
            text += "]";
            open.pop_back();
        }
    };
    for (const auto& t : doc.getTracks()) {
        closeTo(t.folder);
        if (!text.empty() && text.back() != '[')
            text += " ";
        text += t.name.toStdString();
        if (t.kind == TrackKind::Folder) {
            text += "[";
            open.push_back(t.id);
        }
    }
    closeTo({});
    return text;
}

juce::var savedForm(const TimelineDoc& doc) { return juce::JSON::parse(juce::JSON::toString(doc.toVar())); }

juce::DynamicObject* savedTrack(const juce::var& json, int index) {
    return json.getProperty("tracks", {}).getArray()->getReference(index).getDynamicObject();
}

// Every folder's block sits right below its row, and no row names a folder that is not above it.
::testing::AssertionResult isATree(const TimelineDoc& doc) {
    auto rows = synth::trackRowsOf(doc.getTracks());
    const auto before = rows;
    synth::settleTrackRows(rows);
    for (size_t i = 0; i < rows.size(); ++i)
        if (!(rows[i].folder == before[i].folder))
            return ::testing::AssertionFailure() << "row " << i << " does not fit: " << outline(doc);
    return ::testing::AssertionSuccess();
}
} // namespace

// song[ kit[ kick shells[ snare tom ] ] bass ] keys
class TimelineDocNestedFolderTest : public TimelineDocTest {
protected:
    TrackId kick, snare, tom, bass, keys, shells, kit, song;
    void SetUp() override {
        TimelineDocTest::SetUp();
        kick = doc.addTrack(TrackKind::Midi, "kick");
        snare = doc.addTrack(TrackKind::Midi, "snare");
        tom = doc.addTrack(TrackKind::Audio, "tom");
        bass = doc.addTrack(TrackKind::Midi, "bass");
        keys = doc.addTrack(TrackKind::Midi, "keys");
        shells = doc.groupTracks({snare, tom}, "shells", 1);
        kit = doc.groupTracks({kick, shells}, "kit", 2);
        song = doc.groupTracks({kit, bass}, "song", 3);
    }
    int indexOf(TrackId id) const { return synth::rowIndexOf(doc.getTracks(), id); }
    int depthOf(TrackId id) const { return synth::folderDepthOf(doc.getTracks(), *doc.getTrack(id)); }
};

TEST_F(TimelineDocNestedFolderTest, GroupingAFolderPutsItsWholeBlockInsideTheNewOne) {
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare tom]] bass] keys");
    EXPECT_EQ(depthOf(tom), 3);
    EXPECT_EQ(depthOf(song), 0);
    EXPECT_TRUE(isATree(doc));
}

TEST_F(TimelineDocNestedFolderTest, AFolderSelectedWithItsOwnTracksCountsOnce) {
    const int before = listener.calls;
    ASSERT_TRUE(doc.groupTracks({kit, kick, snare, bass}, "low", 1).isValid());
    EXPECT_EQ(listener.calls, before + 1);
    EXPECT_EQ(outline(doc), "song[low[kit[kick shells[snare tom]] bass]] keys") << "made inside the shared folder";
}

TEST_F(TimelineDocNestedFolderTest, TracksOfDifferentFoldersMeetAtTheTopLevel) {
    ASSERT_TRUE(doc.groupTracks({snare, bass}, "new", 1).isValid());
    EXPECT_EQ(outline(doc), "song[kit[kick shells[tom]]] new[snare bass] keys");
    EXPECT_TRUE(isATree(doc));
}

TEST_F(TimelineDocNestedFolderTest, UngroupHandsItsRowsToTheFolderAroundIt) {
    const int before = listener.calls;
    ASSERT_TRUE(doc.ungroupFolder(kit));
    EXPECT_EQ(listener.calls, before + 1);
    EXPECT_EQ(outline(doc), "song[kick shells[snare tom] bass] keys");
    ASSERT_TRUE(doc.ungroupFolder(song));
    EXPECT_EQ(outline(doc), "kick shells[snare tom] bass keys");
}

TEST_F(TimelineDocNestedFolderTest, RemovingAFolderRowKeepsItsRowsOneLevelUp) {
    ASSERT_TRUE(doc.removeTrack(shells));
    EXPECT_EQ(outline(doc), "song[kit[kick snare tom] bass] keys");
    ASSERT_TRUE(doc.removeTrack(kick));
    EXPECT_EQ(outline(doc), "song[kit[snare tom] bass] keys");
    EXPECT_TRUE(isATree(doc));
}

TEST_F(TimelineDocNestedFolderTest, ACopyLandsInTheFolderOfItsSource) {
    const auto copy = doc.duplicateTrack(tom, "tom 2", 0xff112233, {});
    ASSERT_TRUE(copy.isValid());
    EXPECT_EQ(doc.getTrack(copy)->folder, shells);
    EXPECT_EQ(indexOf(copy), indexOf(tom) + 1);
    EXPECT_TRUE(isATree(doc));
}

TEST_F(TimelineDocNestedFolderTest, MovingAFolderCarriesEveryRowInsideIt) {
    ASSERT_TRUE(doc.moveTrack(kit, 3)); // past bass and keys, out at the end of the list
    EXPECT_EQ(outline(doc), "song[bass] keys kit[kick shells[snare tom]]");
    ASSERT_TRUE(doc.moveTrack(kit, 1)); // right under the song row, above bass
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare tom]] bass] keys");
}

TEST_F(TimelineDocNestedFolderTest, AFolderNeverGoesInsideItself) {
    const auto before = outline(doc);
    const int calls = listener.calls;
    EXPECT_FALSE(doc.placeTracks({kit}, TrackSpot{shells, {}}));
    EXPECT_FALSE(doc.placeTracks({kit}, TrackSpot{kit, {}}));
    EXPECT_FALSE(doc.setTrackOrder({song, kick, kit, shells, snare, tom, bass, keys}, {kit}))
        << "its tracks must follow it";
    EXPECT_EQ(outline(doc), before);
    EXPECT_EQ(listener.calls, calls);
}

// The drop rule: the deepest folder that holds both the row above and the row below.
TEST_F(TimelineDocNestedFolderTest, ADropJoinsTheDeepestFolderAroundBothNeighbours) {
    struct Case {
        const char* what;
        std::vector<TrackId> order;
        const char* result;
    };
    const Case cases[] = {
        {"between two tracks of the innermost folder",
         {song, kit, kick, shells, snare, keys, tom, bass},
         "song[kit[kick shells[snare keys tom]] bass]"},
        {"right under a folder row",
         {song, kit, kick, shells, keys, snare, tom, bass},
         "song[kit[kick shells[keys snare tom]] bass]"},
        {"above an inner folder, inside the one around it",
         {song, kit, kick, keys, shells, snare, tom, bass},
         "song[kit[kick keys shells[snare tom]] bass]"},
        {"at the end of two folders at once: outside both",
         {song, kit, kick, shells, snare, tom, keys, bass},
         "song[kit[kick shells[snare tom]] keys bass]"},
        {"at the end of the outermost folder",
         {song, kit, kick, shells, snare, tom, bass, keys},
         "song[kit[kick shells[snare tom]] bass] keys"},
    };
    const auto start = doc.toVar();
    for (const auto& c : cases) {
        ASSERT_TRUE(doc.fromVar(start));
        ASSERT_TRUE(doc.setTrackOrder(c.order, {keys})) << c.what;
        EXPECT_EQ(outline(doc), c.result) << c.what;
    }
}

TEST_F(TimelineDocNestedFolderTest, ATrackKeepsItsFolderWhenOneAroundItIsCarriedAlong) {
    ASSERT_TRUE(doc.setTrackOrder({keys, song, kit, kick, shells, snare, tom, bass}, {song, snare}));
    EXPECT_EQ(outline(doc), "keys song[kit[kick shells[snare tom]] bass]");
}

TEST_F(TimelineDocNestedFolderTest, PlacingOnAFolderPutsTheRowsAtItsEnd) {
    ASSERT_TRUE(doc.placeTracks({keys}, TrackSpot{kit, {}}));
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare tom] keys] bass]");
    const auto pads = doc.addTrack(TrackKind::Midi, "pads");
    const auto low = doc.groupTracks({pads}, "low", 1);
    ASSERT_TRUE(doc.placeTracks({low}, TrackSpot{shells, {}}));
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare tom low[pads]] keys] bass]") << "a folder into a folder";
}

// A row that ends up in the same place but in another folder is an edit of its own: one step, saved and undoable.
TEST_F(TimelineDocNestedFolderTest, LeavingAFolderWithoutChangingTheOrderIsOneEdit) {
    const int before = listener.calls;
    ASSERT_TRUE(doc.placeTracks({tom}, synth::spotBelow(synth::trackRowsOf(doc.getTracks()), shells)));
    EXPECT_EQ(listener.calls, before + 1);
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare] tom] bass] keys");
    ASSERT_TRUE(doc.placeTracks({tom}, synth::spotBelow(synth::trackRowsOf(doc.getTracks()), shells)));
    EXPECT_EQ(listener.calls, before + 1) << "already there";
}

TEST_F(TimelineDocNestedFolderTest, StepsWalkInAndOutOfFoldersOneLevelAtATime) {
    const std::vector<std::string> down = {
        "keys song[kit[kick shells[snare tom]] bass]", "song[keys kit[kick shells[snare tom]] bass]",
        "song[kit[keys kick shells[snare tom]] bass]", "song[kit[kick keys shells[snare tom]] bass]",
        "song[kit[kick shells[keys snare tom]] bass]", "song[kit[kick shells[snare keys tom]] bass]",
        "song[kit[kick shells[snare tom keys]] bass]", "song[kit[kick shells[snare tom] keys] bass]",
        "song[kit[kick shells[snare tom]] keys bass]", "song[kit[kick shells[snare tom]] bass keys]",
        "song[kit[kick shells[snare tom]] bass] keys"};
    ASSERT_TRUE(doc.moveTrack(keys, 0));
    ASSERT_EQ(outline(doc), down.front());
    for (size_t i = 1; i < down.size(); ++i) {
        const int before = listener.calls;
        ASSERT_TRUE(doc.stepTracks({keys}, 1)) << i;
        EXPECT_EQ(outline(doc), down[i]);
        EXPECT_EQ(listener.calls, before + 1);
    }
    EXPECT_FALSE(doc.stepTracks({keys}, 1)) << "the end of the list";
    for (size_t i = down.size() - 1; i-- > 0;) {
        ASSERT_TRUE(doc.stepTracks({keys}, -1)) << i;
        EXPECT_EQ(outline(doc), down[i]) << "Up is Down backwards";
    }
    EXPECT_FALSE(doc.stepTracks({keys}, -1));
}

TEST_F(TimelineDocNestedFolderTest, StepsGoPastACollapsedFolderAndAnEmptyOneOpens) {
    ASSERT_TRUE(doc.setFolderCollapsed(song, true));
    ASSERT_TRUE(doc.stepTracks({keys}, -1));
    EXPECT_EQ(outline(doc), "keys song[kit[kick shells[snare tom]] bass]") << "never into rows that do not show";
    ASSERT_TRUE(doc.stepTracks({song}, -1));
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare tom]] bass] keys") << "a folder steps with its block";
}

TEST_F(TimelineDocNestedFolderTest, SelectedRowsStepTogetherAndStopTogether) {
    ASSERT_TRUE(doc.stepTracks({snare, tom}, -1)); // both leave upwards, in order, and their folder stays, empty
    EXPECT_EQ(outline(doc), "song[kit[kick snare tom shells[]] bass] keys");
    ASSERT_TRUE(doc.stepTracks({bass, keys}, 1));
    EXPECT_EQ(outline(doc), "song[kit[kick snare tom shells[]]] bass keys");
    EXPECT_FALSE(doc.stepTracks({bass, keys}, 1)) << "the last one is at the end, so the one above it stays too";
}

TEST_F(TimelineDocNestedFolderTest, AStepPastTracksAlwaysPassesOne) {
    // The mixer shows no folder rows, so a press there must change what it shows.
    ASSERT_TRUE(doc.stepTracks({keys}, -1, /*pastTracks=*/true));
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare tom]] keys bass]");
    ASSERT_TRUE(doc.stepTracks({keys}, 1, true));
    EXPECT_EQ(outline(doc), "song[kit[kick shells[snare tom]] bass keys]");
    ASSERT_FALSE(doc.stepTracks({keys}, 1, true)) << "nothing after it to pass";
}

TEST_F(TimelineDocNestedFolderTest, ARowHidesWhileAnyFolderAroundItIsCollapsed) {
    const auto hidden = [&](TrackId id) { return synth::isHiddenByFolder(doc, *doc.getTrack(id)); };
    ASSERT_TRUE(doc.setFolderCollapsed(shells, true));
    ASSERT_TRUE(doc.setFolderCollapsed(song, true));
    for (const auto id : {kit, kick, shells, snare, tom, bass})
        EXPECT_TRUE(hidden(id)) << id.value;
    EXPECT_FALSE(hidden(song));
    EXPECT_FALSE(hidden(keys));
    ASSERT_TRUE(doc.setFolderCollapsed(song, false));
    EXPECT_FALSE(hidden(shells));
    EXPECT_TRUE(hidden(snare)) << "the inner folder keeps its own state";
}

TEST_F(TimelineDocNestedFolderTest, EveryFolderAroundATrackMutesAndSolosIt) {
    ASSERT_TRUE(doc.setTrackMuted(song, true));
    EXPECT_TRUE(synth::isMutedWithFolder(doc, *doc.getTrack(tom)));
    EXPECT_TRUE(synth::isMutedByFolderOnly(doc, *doc.getTrack(shells))) << "a folder is muted by the one around it";
    EXPECT_FALSE(synth::isMutedWithFolder(doc, *doc.getTrack(keys)));
    ASSERT_TRUE(doc.setTrackMuted(shells, true));
    EXPECT_EQ(synth::mutingFolderOf(doc, *doc.getTrack(tom))->id, shells) << "the nearest one is the one named";
    EXPECT_EQ(synth::mutingFolderOf(doc, *doc.getTrack(kick))->id, song);

    ASSERT_TRUE(doc.setTrackSoloed(kit, true));
    const auto snapshot = synth::TimelineSnapshot::buildFrom(doc);
    ASSERT_EQ(snapshot->tracks.size(), 5u) << "folder rows play nothing";
    EXPECT_TRUE(snapshot->anySoloed);
    for (const auto& info : snapshot->tracks) {
        const bool inKit = info.trackId == kick.value || info.trackId == snare.value || info.trackId == tom.value;
        EXPECT_EQ(info.soloed, inKit) << info.trackId;
        EXPECT_EQ(info.muted, info.trackId != keys.value) << info.trackId;
    }
}

TEST_F(TimelineDocNestedFolderTest, SaveAndLoadKeepEveryLevel) {
    doc.setFolderCollapsed(kit, true);
    doc.setTrackMuted(shells, true);
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(savedForm(doc)));
    EXPECT_EQ(dump(loaded), dump(doc));
    EXPECT_EQ(outline(loaded), outline(doc));
    EXPECT_TRUE(loaded.getTrack(kit)->collapsed);
    EXPECT_TRUE(loaded.getTrack(shells)->muted);
}

TEST_F(TimelineDocNestedFolderTest, AFlatProjectSavesTheSameBytesAfterALoad) {
    TimelineDoc flat;
    const auto one = flat.addTrack(TrackKind::Midi, "one");
    const auto two = flat.addTrack(TrackKind::Audio, "two");
    flat.addTrack(TrackKind::Midi, "three");
    for (const bool grouped : {false, true}) {
        if (grouped)
            ASSERT_TRUE(flat.groupTracks({one, two}, "pair", 1).isValid());
        const auto text = juce::JSON::toString(flat.toVar());
        TimelineDoc loaded;
        ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(text)));
        EXPECT_EQ(juce::JSON::toString(loaded.toVar()), text);
    }
}

// Damaged files: each of these opens as a list whose blocks are contiguous, with every track still there.
TEST_F(TimelineDocNestedFolderTest, ACircleOfFoldersOpensAsATree) {
    const auto json = savedForm(doc);
    savedTrack(json, indexOf(song))->setProperty("folder", static_cast<juce::int64>(shells.value));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(json));
    EXPECT_EQ(outline(loaded), outline(doc)) << "the row that closed the circle is top level again";

    const auto self = savedForm(doc);
    savedTrack(self, indexOf(kit))->setProperty("folder", static_cast<juce::int64>(kit.value));
    TimelineDoc other;
    ASSERT_TRUE(other.fromVar(self));
    EXPECT_TRUE(isATree(other));
    EXPECT_EQ(other.getTracks().size(), doc.getTracks().size());
    EXPECT_EQ(other.getTrack(tom)->folder, shells);
}

TEST_F(TimelineDocNestedFolderTest, AMissingFolderAndABlockFarFromItsRowOpenAsATree) {
    auto json = savedForm(doc);
    savedTrack(json, indexOf(kit))->setProperty("folder", 999);
    TimelineDoc dangling;
    ASSERT_TRUE(dangling.fromVar(json));
    EXPECT_EQ(outline(dangling), outline(doc)) << "a stray row inside a block joins that block";

    json = savedForm(doc);
    savedTrack(json, indexOf(song))->setProperty("folder", 999);
    TimelineDoc topLevel;
    ASSERT_TRUE(topLevel.fromVar(json));
    EXPECT_EQ(outline(topLevel), outline(doc)) << "one with no block around it is top level";

    json = savedForm(doc);
    auto* rows = json.getProperty("tracks", {}).getArray();
    rows->move(indexOf(shells), rows->size() - 1); // the folder's row at the end, its tracks still above
    TimelineDoc scattered;
    ASSERT_TRUE(scattered.fromVar(json));
    EXPECT_TRUE(isATree(scattered)) << outline(scattered);
    EXPECT_EQ(scattered.getTracks().size(), doc.getTracks().size());
}

TEST_F(TimelineDocNestedFolderTest, AVeryDeepChainLoads) {
    auto json = savedForm(doc);
    auto* rows = json.getProperty("tracks", {}).getArray();
    const auto sample = juce::JSON::toString(rows->getReference(indexOf(shells)));
    rows->clear();
    for (int i = 0; i < 200; ++i) {
        auto row = juce::JSON::parse(sample);
        row.getDynamicObject()->setProperty("id", 100 + i);
        row.getDynamicObject()->setProperty("folder", i == 0 ? 299 : 99 + i); // the first names the last: a circle too
        rows->add(row);
    }
    TimelineDoc deep;
    ASSERT_TRUE(deep.fromVar(json));
    ASSERT_EQ(deep.getTracks().size(), 200u);
    EXPECT_EQ(synth::folderDepthOf(deep.getTracks(), deep.getTracks().back()), 199);
}

// Whatever a user does, in any order: the list stays a tree, no track is lost, and what is saved is what loads.
TEST_F(TimelineDocNestedFolderTest, AnySequenceOfEditsKeepsATreeThatSavesAndLoads) {
    const auto start = doc.toVar();
    for (unsigned seed = 1; seed <= 12; ++seed) {
        std::mt19937 rng(seed);
        ASSERT_TRUE(doc.fromVar(start));
        const auto pick = [&] { return doc.getTracks()[rng() % doc.getTracks().size()].id; };
        for (int step = 0; step < 150 && doc.getTracks().size() > 2; ++step) {
            std::vector<TrackId> plain;
            for (const auto& t : doc.getTracks())
                if (t.kind != TrackKind::Folder)
                    plain.push_back(t.id);
            const std::vector<TrackId> some{pick(), pick()};
            const bool down = rng() % 2 == 0;
            switch (rng() % 7) {
            case 0:
                if (doc.getTracks().size() < 24)
                    doc.groupTracks(some, "g", 1);
                break;
            case 1:
                doc.ungroupFolder(some[0]);
                break;
            case 2:
                doc.moveTrack(some[0], static_cast<int>(rng() % doc.getTracks().size()));
                break;
            case 3:
                doc.placeTracks(some, TrackSpot{pick(), {}});
                break;
            case 4:
                doc.stepTracks(some, down ? 1 : -1, rng() % 2 == 0);
                break;
            case 5:
                doc.setFolderCollapsed(some[0], down);
                break;
            default:
                if (doc.getTracks().size() < 24)
                    doc.duplicateTrack(some[0], "copy", 0xff112233, {});
                break;
            }
            ASSERT_TRUE(isATree(doc)) << "seed " << seed << " step " << step;
            for (const auto id : plain)
                ASSERT_NE(doc.getTrack(id), nullptr) << "seed " << seed << " step " << step;
            TimelineDoc loaded;
            ASSERT_TRUE(loaded.fromVar(doc.toVar()));
            ASSERT_EQ(dump(loaded), dump(doc)) << "seed " << seed << " step " << step;
        }
    }
}
