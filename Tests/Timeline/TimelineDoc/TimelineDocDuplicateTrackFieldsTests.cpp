// Concern: duplicateTrack copies every Track field that is meant to travel (the sibling-gap guard: a field added to
// Track but not to duplicateTrack).
#include "Timeline/TakeComp.h"
#include "TimelineDocTestHelpers.h"

using synth::AudioInputChoice;
using synth::MonitorMode;
using synth::Take;

namespace {

// Fills every field of an Audio track with a non-default value and returns its id.
TrackId buildFullyPopulatedTrack(TimelineDoc& doc) {
    const auto track = doc.addTrack(TrackKind::Audio, "Vox");
    doc.setTrackBinding(track, "n1");
    doc.setTrackMuted(track, true);
    doc.setTrackSoloed(track, true);
    doc.setTrackArmed(track, true);
    doc.setTrackHeightScale(track, 2.0);
    doc.setTrackMidiInput(track, "dev-1", "Keystation", 3);
    AudioInputChoice input;
    input.kind = AudioInputChoice::Kind::Device;
    input.firstChannel = 2;
    input.numChannels = 2;
    input.deviceName = "Interface";
    input.inputName = "Mic 2";
    doc.setTrackAudioInput(track, input);
    doc.setTrackMonitorMode(track, MonitorMode::On);
    doc.addClip(track, 4.0, 2.0, "Verse");
    doc.addClip(track, 12.0, 4.0, "Chorus");
    const auto lane = doc.addLane(track, "n1", "cutoff", makeRange(0.0f, 1.0f, 0.5f));
    doc.addBreakpoint(lane, 1.0, 0.5);
    for (int i = 0; i < 2; ++i) {
        const auto takeLane = doc.addTakeLane(track);
        const auto clip = doc.addClip({track, takeLane}, 0.0, 8.0, "Take");
        doc.setClipAsset(clip, "Audio/take-" + juce::String(i + 1) + ".wav", 0.25 * i);
        doc.setSoloTakeLane(track, takeLane);
    }
    doc.setTakeLaneHeightScale(track, 1.5);
    doc.groupTracks({track}, "Group", 0xff445566);
    synth::TrackFreeze freeze;
    freeze.assetRef = "Audio/freeze-1.wav";
    freeze.stripUuid = "strip-1";
    freeze.lengthBeats = 8.0;
    freeze.bpm = 120.0;
    doc.setTrackFreeze(track, freeze);
    return track;
}

// A new Track field makes the binding below fail to compile: copy it in TimelineDoc::duplicateTrack (or list it there
// as deliberately left out), then name it here and in the comparisons of the test.
void bindsEveryTrackField(const Track& track) {
    const auto& [id, kind, name, colour, muted, soloed, armed, folder, collapsed, heightScale, bindingUuid, midiInputId,
                 midiInputName, midiInputChannel, audioInput, monitorMode, clips, takeLanes, soloLane,
                 takeLaneHeightScale, lanes, freeze, orphaned] = track;
    (void)id, (void)kind, (void)name, (void)colour, (void)muted, (void)soloed, (void)armed, (void)folder,
        (void)collapsed, (void)heightScale, (void)bindingUuid, (void)midiInputId, (void)midiInputName,
        (void)midiInputChannel, (void)audioInput, (void)monitorMode, (void)clips, (void)takeLanes, (void)soloLane,
        (void)takeLaneHeightScale, (void)lanes, (void)freeze, (void)orphaned;
}

} // namespace

TEST_F(TimelineDocTest, DuplicateTrackCopiesEveryField) {
    const auto source = buildFullyPopulatedTrack(doc);
    const auto copyId = doc.duplicateTrack(source, "Vox copy", 0xff102030, {{"n1", "n1-copy"}});
    ASSERT_TRUE(copyId.isValid());
    const Track from = *doc.getTrack(source);
    const Track to = *doc.getTrack(copyId);
    bindsEveryTrackField(from);

    // Every field is non-default on the source, so a field the copy leaves out shows up below.
    ASSERT_TRUE(from.muted && from.soloed && from.armed && from.folder.isValid() && from.freeze.active());
    ASSERT_EQ(from.takeLanes.size(), 2u);
    ASSERT_TRUE(from.soloLane.isValid() && from.takeLaneHeightScale != 1.0);

    // Must differ: ids, the name and colour given, solo and armed (a copy starts off), freeze (the copy plays live),
    // collapsed (Folder rows only), orphaned (runtime).
    EXPECT_NE(to.id, from.id);
    EXPECT_EQ(to.name, "Vox copy");
    EXPECT_EQ(to.colourArgb, 0xff102030u);
    EXPECT_FALSE(to.soloed);
    EXPECT_FALSE(to.armed);
    EXPECT_FALSE(to.freeze.active());
    EXPECT_FALSE(to.collapsed);
    EXPECT_FALSE(to.orphaned);

    EXPECT_EQ(to.kind, from.kind);
    EXPECT_EQ(to.muted, from.muted);
    EXPECT_EQ(to.folder, from.folder);
    EXPECT_EQ(to.heightScale, from.heightScale);
    EXPECT_EQ(to.bindingUuid, "n1-copy") << "re-pointed through the uuid map";
    EXPECT_EQ(to.midiInputId, from.midiInputId);
    EXPECT_EQ(to.midiInputName, from.midiInputName);
    EXPECT_EQ(to.midiInputChannel, from.midiInputChannel);
    EXPECT_EQ(to.audioInput, from.audioInput);
    EXPECT_EQ(to.monitorMode, from.monitorMode);
    EXPECT_EQ(to.takeLaneHeightScale, from.takeLaneHeightScale);
    ASSERT_EQ(to.takeLanes.size(), from.takeLanes.size());
    for (size_t i = 0; i < from.takeLanes.size(); ++i) {
        EXPECT_NE(to.takeLanes[i].id, from.takeLanes[i].id);
        EXPECT_EQ(to.takeLanes[i].name, from.takeLanes[i].name);
        ASSERT_EQ(to.takeLanes[i].clips.size(), from.takeLanes[i].clips.size());
        for (size_t c = 0; c < from.takeLanes[i].clips.size(); ++c) {
            const auto& was = from.takeLanes[i].clips[c];
            const auto& now = to.takeLanes[i].clips[c];
            EXPECT_NE(now.id, was.id);
            EXPECT_EQ(now.assetRef, was.assetRef);
            EXPECT_EQ(now.startBeat, was.startBeat);
            EXPECT_EQ(now.lengthBeats, was.lengthBeats);
            EXPECT_EQ(now.sourceStartSeconds, was.sourceStartSeconds);
        }
    }
    EXPECT_EQ(to.soloLane, to.takeLanes[1].id) << "the copy solos its own lane, not the source's";

    ASSERT_EQ(to.clips.size(), from.clips.size());
    for (size_t i = 0; i < from.clips.size(); ++i) {
        EXPECT_NE(to.clips[i].id, from.clips[i].id);
        EXPECT_EQ(to.clips[i].startBeat, from.clips[i].startBeat);
        EXPECT_EQ(to.clips[i].lengthBeats, from.clips[i].lengthBeats);
        EXPECT_EQ(to.clips[i].name, from.clips[i].name);
    }
    ASSERT_EQ(to.lanes.size(), from.lanes.size());
    for (size_t i = 0; i < from.lanes.size(); ++i) {
        EXPECT_NE(to.lanes[i].id, from.lanes[i].id);
        EXPECT_EQ(to.lanes[i].nodeUuid, "n1-copy");
        EXPECT_EQ(to.lanes[i].paramId, from.lanes[i].paramId);
        EXPECT_EQ(to.lanes[i].points.size(), from.lanes[i].points.size());
    }
}
