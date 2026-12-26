// TimelineDoc freeze tests: the state, its saved form, an old file, the lock on a frozen track's clips and notes, and
// what the snapshot plays for it (docs/timeline/freeze.md).

#include "Timeline/TimelineSnapshot.h"
#include "Timeline/TrackFolders.h"
#include "TimelineDocTestHelpers.h"

namespace {
synth::TrackFreeze makeFreeze() {
    synth::TrackFreeze freeze;
    freeze.assetRef = "Audio/freeze-1.wav";
    freeze.stripUuid = "strip-uuid-1";
    freeze.startBeat = 2.0;
    freeze.lengthBeats = 10.0;
    freeze.bpm = 120.0;
    return freeze;
}
} // namespace

class TimelineDocFreezeTest : public TimelineDocTest {
protected:
    TrackId lead, drums;
    ClipId clip;
    NoteId note;
    void SetUp() override {
        TimelineDocTest::SetUp();
        lead = doc.addTrack(TrackKind::Midi, "Lead");
        drums = doc.addTrack(TrackKind::Midi, "Drums");
        clip = doc.addClip(lead, 2.0, 8.0, "Riff");
        note = doc.addNote(clip, makeNote(0.0, 60, 2.0));
        doc.addClip(drums, 0.0, 4.0, "Beat");
    }
};

TEST_F(TimelineDocFreezeTest, FreezingIsOneMutationAndUnfreezingIsOneMore) {
    const int before = listener.calls;
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    EXPECT_EQ(listener.calls, before + 1);
    EXPECT_TRUE(doc.getTrack(lead)->freeze.active());
    EXPECT_TRUE(doc.hasFrozenTrack());

    EXPECT_TRUE(doc.setTrackFreeze(lead, makeFreeze())) << "the same freeze again is a no-op";
    EXPECT_EQ(listener.calls, before + 1);

    ASSERT_TRUE(doc.setTrackFreeze(lead, synth::TrackFreeze{}));
    EXPECT_EQ(listener.calls, before + 2);
    EXPECT_FALSE(doc.getTrack(lead)->freeze.active());
    EXPECT_FALSE(doc.hasFrozenTrack());
}

TEST_F(TimelineDocFreezeTest, OnlyMidiAndAudioTracksFreezeAndABadFreezeIsRefused) {
    const auto folder = doc.groupTracks({lead, drums}, "Group", 1);
    EXPECT_FALSE(doc.setTrackFreeze(folder, makeFreeze())) << "a folder row plays nothing";
    EXPECT_FALSE(doc.setTrackFreeze(TrackId{999}, makeFreeze()));
    auto escaping = makeFreeze();
    escaping.assetRef = "../outside.wav";
    EXPECT_FALSE(doc.setTrackFreeze(lead, escaping)) << "the clips' asset-ref rule holds";
    auto empty = makeFreeze();
    empty.lengthBeats = 0.0;
    EXPECT_FALSE(doc.setTrackFreeze(lead, empty));
    EXPECT_FALSE(doc.hasFrozenTrack());
}

TEST_F(TimelineDocFreezeTest, AFrozenTrackLocksItsClipsNotesAndLanesButStaysReadable) {
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    const auto frozenDump = dump(doc);

    EXPECT_FALSE(doc.addClip(lead, 20.0, 4.0, "New").isValid());
    EXPECT_FALSE(doc.removeClip(clip));
    EXPECT_FALSE(doc.moveClip(clip, 4.0));
    EXPECT_FALSE(doc.resizeClip(clip, 2.0));
    EXPECT_FALSE(doc.setClipMuted(clip, true));
    EXPECT_FALSE(doc.splitClip(clip, 5.0).first.isValid());
    EXPECT_FALSE(doc.removeNote(note));
    EXPECT_FALSE(doc.moveNote(note, 1.0, 62));
    EXPECT_FALSE(doc.addNote(clip, makeNote(4.0, 64)).isValid());
    EXPECT_FALSE(doc.addLane(lead, "node-1", "cutoff", makeRange(0.0f, 1.0f, 0.5f)).isValid());
    const auto beat = doc.getTrack(drums)->clips[0].id;
    EXPECT_FALSE(doc.moveClipToTrack(beat, lead, 1.0)) << "nothing is dropped onto a frozen track";
    EXPECT_EQ(dump(doc), frozenDump) << "every refused edit left the doc as it was";

    EXPECT_NE(doc.getClip(clip), nullptr) << "reading is not locked";
    EXPECT_NE(doc.getNote(note), nullptr);
    EXPECT_EQ(doc.getTrackForClip(clip)->id, lead);

    EXPECT_TRUE(doc.moveClip(doc.getTrack(drums)->clips[0].id, 1.0)) << "other tracks edit as before";
    EXPECT_TRUE(doc.setTrackMuted(lead, true)) << "mute, solo and name are not edits of the music";
    EXPECT_TRUE(doc.setTrackName(lead, "Lead (heavy)"));
}

TEST_F(TimelineDocFreezeTest, UnfreezingMakesTheTrackEditableExactlyAsItWas) {
    const auto before = dump(doc);
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    ASSERT_TRUE(doc.setTrackFreeze(lead, synth::TrackFreeze{}));
    EXPECT_EQ(dump(doc), before) << "a freeze that was undone leaves no trace in the saved form";
    EXPECT_TRUE(doc.moveClip(clip, 4.0));
    EXPECT_TRUE(doc.moveNote(note, 1.0, 62));
}

TEST_F(TimelineDocFreezeTest, TimeAndSectionEditsWaitWhileAnyTrackIsFrozen) {
    ASSERT_TRUE(doc.insertTime(0.0, 4.0, 0.5));
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    const auto frozenDump = dump(doc);
    EXPECT_FALSE(doc.insertTime(0.0, 4.0, 0.5));
    EXPECT_FALSE(doc.deleteTime(0.0, 2.0, 0.5));
    EXPECT_EQ(dump(doc), frozenDump);
    ASSERT_TRUE(doc.setTrackFreeze(lead, synth::TrackFreeze{}));
    EXPECT_TRUE(doc.insertTime(0.0, 4.0, 0.5));
}

// Every section and time edit says why it was refused, once, and leaves the doc as it was.
TEST_F(TimelineDocFreezeTest, ARefusedSectionOrTimeEditKeepsItsReasonForTheApp) {
    const auto verse = doc.makeSection(0.0, 8.0, "Verse", 0, 0.5);
    doc.makeSection(8.0, 16.0, "Chorus", 0, 0.5);
    const auto first = doc.getPlacements()[0].id;
    ASSERT_GT(doc.addVariation(first), 0);
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    const auto before = juce::JSON::toString(doc.toVar());
    const auto expectRefused = [&](const char* what, const std::function<void()>& edit) {
        SCOPED_TRACE(what);
        edit();
        EXPECT_EQ(doc.takeRefusal(), "Unfreeze " + doc.getTrack(lead)->name + " to move sections or change time");
        EXPECT_FALSE(doc.hasRefusal());
        EXPECT_EQ(juce::JSON::toString(doc.toVar()), before);
    };
    using synth::SectionDropMode;
    expectRefused("insert time", [&] { EXPECT_FALSE(doc.insertTime(0.0, 4.0, 0.5)); });
    expectRefused("delete time", [&] { EXPECT_FALSE(doc.deleteTime(0.0, 4.0, 0.5)); });
    expectRefused("move", [&] { EXPECT_FALSE(doc.movePlacement(first, 24.0, SectionDropMode::MakeRoom, 0.5)); });
    expectRefused("place again",
                  [&] { EXPECT_FALSE(doc.placeSection(verse, 24.0, SectionDropMode::Cover, 0.5).isValid()); });
    expectRefused("delete with bars", [&] { EXPECT_FALSE(doc.deletePlacementAndBars(first, 0.5)); });
    expectRefused("switch variation", [&] { EXPECT_FALSE(doc.setPlacementVariation(first, 0)); });
    EXPECT_FALSE(doc.isSectionEditUnfinished());
}

TEST_F(TimelineDocFreezeTest, SaveAndLoadKeepTheFreezeAndAnOldFileLoadsUnfrozen) {
    const auto unfrozenJson = juce::JSON::toString(doc.toVar());
    EXPECT_FALSE(unfrozenJson.contains("freeze")) << "a project that never froze anything saves as it always did";
    TimelineDoc old;
    ASSERT_TRUE(old.fromVar(juce::JSON::parse(unfrozenJson)));
    EXPECT_FALSE(old.hasFrozenTrack());
    EXPECT_EQ(dump(old), dump(doc));

    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(juce::JSON::parse(juce::JSON::toString(doc.toVar()))));
    EXPECT_EQ(dump(loaded), dump(doc));
    const auto& freeze = loaded.getTrack(lead)->freeze;
    EXPECT_EQ(freeze.assetRef, "Audio/freeze-1.wav");
    EXPECT_EQ(freeze.stripUuid, "strip-uuid-1");
    EXPECT_DOUBLE_EQ(freeze.startBeat, 2.0);
    EXPECT_DOUBLE_EQ(freeze.lengthBeats, 10.0);
    EXPECT_DOUBLE_EQ(freeze.bpm, 120.0);
}

TEST_F(TimelineDocFreezeTest, AMalformedFreezeLoadsAsNotFrozenAndNeverFailsTheLoad) {
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    auto json = juce::JSON::parse(juce::JSON::toString(doc.toVar()));
    auto* tracks = json.getProperty("tracks", {}).getArray();
    ASSERT_NE(tracks, nullptr);
    auto* freeze = tracks->getReference(0).getDynamicObject()->getProperty("freeze").getDynamicObject();
    ASSERT_NE(freeze, nullptr);
    freeze->setProperty("assetRef", "/etc/passwd");
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(json));
    EXPECT_FALSE(loaded.hasFrozenTrack());
    EXPECT_EQ(loaded.getTrack(lead)->clips.size(), 1u) << "the music itself loaded";
}

TEST_F(TimelineDocFreezeTest, ADuplicatedTrackIsNotFrozen) {
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    const auto copy = doc.duplicateTrack(lead, "Lead copy", 0xff112233, {});
    ASSERT_TRUE(copy.isValid());
    EXPECT_FALSE(doc.getTrack(copy)->freeze.active());
}

TEST_F(TimelineDocFreezeTest, TheSnapshotPlaysTheCopyIntoItsStripAndFollowsMuteAndSolo) {
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    auto snapshot = synth::TimelineSnapshot::buildFrom(doc);
    ASSERT_TRUE(snapshot->selfCheck());
    ASSERT_EQ(snapshot->tracks.size(), 3u) << "the two tracks and the frozen copy";

    const auto& player = snapshot->tracks[1]; // right after the track it belongs to
    EXPECT_EQ(player.kind, static_cast<int>(TrackKind::Audio));
    EXPECT_STREQ(player.bindingUuid, "strip-uuid-1") << "the strip finds its copy by its own uuid";
    EXPECT_LT(player.trackId, 0) << "never meets a doc track id";
    ASSERT_EQ(player.numAudioClips, 1);
    const auto& playing = snapshot->audioClips[(size_t)player.firstAudioClip];
    EXPECT_STREQ(playing.assetRef, "Audio/freeze-1.wav");
    EXPECT_DOUBLE_EQ(playing.startBeat, 2.0);
    EXPECT_DOUBLE_EQ(playing.lengthBeats, 10.0);
    EXPECT_DOUBLE_EQ(playing.sourceBpm, 120.0) << "it follows the song's tempo";
    EXPECT_LT(playing.clipId, 0);
    EXPECT_FALSE(player.muted);

    ASSERT_TRUE(doc.setTrackMuted(lead, true));
    snapshot = synth::TimelineSnapshot::buildFrom(doc);
    EXPECT_TRUE(snapshot->tracks[1].muted) << "the track's own mute silences the copy";
    ASSERT_TRUE(doc.setTrackMuted(lead, false));
    ASSERT_TRUE(doc.setTrackSoloed(drums, true));
    snapshot = synth::TimelineSnapshot::buildFrom(doc);
    EXPECT_TRUE(snapshot->anySoloed);
    EXPECT_FALSE(snapshot->tracks[1].soloed) << "a solo elsewhere gates the copy like the live track";
    ASSERT_TRUE(doc.setTrackSoloed(drums, false));
    ASSERT_TRUE(doc.setTrackSoloed(lead, true));
    snapshot = synth::TimelineSnapshot::buildFrom(doc);
    EXPECT_TRUE(snapshot->tracks[1].soloed) << "soloing the frozen track keeps its copy audible";
}

TEST_F(TimelineDocFreezeTest, AFolderMuteSilencesAFrozenMember) {
    const auto folder = doc.groupTracks({lead}, "Group", 1);
    ASSERT_TRUE(folder.isValid());
    ASSERT_TRUE(doc.setTrackFreeze(lead, makeFreeze()));
    ASSERT_TRUE(doc.setTrackMuted(folder, true));
    const auto snapshot = synth::TimelineSnapshot::buildFrom(doc);
    ASSERT_EQ(snapshot->tracks.size(), 3u);
    EXPECT_TRUE(snapshot->tracks[1].muted) << "the copy plays under the folder's mute like the live member";
}
