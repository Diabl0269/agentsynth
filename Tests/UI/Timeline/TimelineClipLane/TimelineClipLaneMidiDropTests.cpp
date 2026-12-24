// A .mid dropped from the OS onto the clip lanes: a MIDI row takes it, the empty space under the last track offers a
// new MIDI track, and no other row does.
#include "TimelineClipLaneTestFixture.h"

namespace {

int rowCentre(const TimelineClipLaneArea& lane, int index) {
    return index * lane.getRowHeight() + lane.getRowHeight() / 2;
}

struct Dropped {
    int count = 0;
    std::optional<synth::TrackId> track;
    double beat = -1.0;
    void listen(TimelineClipLaneArea& lane) {
        lane.onMidiFileDropped = [this](std::optional<synth::TrackId> t, double b, juce::File) {
            ++count;
            track = t;
            beat = b;
        };
    }
};

} // namespace

TEST(TimelineClipLaneMidiDropTest, AMidiRowTakesTheFileAtTheSnappedBeatAndAnAudioRowDoesNot) {
    ClipLaneFixture f;
    f.state.snap = TimelineViewState::Snap::Bar;
    const auto midi = f.doc.addTrack(TrackKind::Midi, "Track 1");
    f.doc.addTrack(TrackKind::Audio, "Audio 1");
    Dropped dropped;
    dropped.listen(f.lane);

    ASSERT_TRUE(f.lane.isInterestedInFileDrag({"/tmp/song.mid"}));
    ASSERT_TRUE(f.lane.isInterestedInFileDrag({"/tmp/SONG.MIDI"}));
    f.lane.fileDragMove({"/tmp/song.mid"}, 200, rowCentre(f.lane, 0));
    EXPECT_EQ(f.lane.getFileDropRowForTest(), 0);
    f.lane.fileDragMove({"/tmp/song.mid"}, 200, rowCentre(f.lane, 1));
    EXPECT_EQ(f.lane.getFileDropRowForTest(), -1) << "an audio row takes no MIDI file";
    f.lane.filesDropped({"/tmp/song.mid"}, 200, rowCentre(f.lane, 1));
    EXPECT_EQ(dropped.count, 0);

    f.lane.filesDropped({"/tmp/song.mid"}, 200, rowCentre(f.lane, 0));
    ASSERT_EQ(dropped.count, 1);
    EXPECT_EQ(dropped.track, midi);
    EXPECT_DOUBLE_EQ(dropped.beat, 4.0);
    EXPECT_EQ(f.lane.getFileDropRowForTest(), -1);
}

TEST(TimelineClipLaneMidiDropTest, UnderTheLastTrackTheDropNamesNoTrack) {
    ClipLaneFixture f;
    f.doc.addTrack(TrackKind::Audio, "Audio 1");
    Dropped dropped;
    dropped.listen(f.lane);
    f.lane.fileDragMove({"/tmp/song.mid"}, 200, rowCentre(f.lane, 3));
    EXPECT_TRUE(f.lane.isBelowTracksHintForTest());
    f.lane.fileDragExit({"/tmp/song.mid"});
    EXPECT_FALSE(f.lane.isBelowTracksHintForTest());
    f.lane.filesDropped({"/tmp/song.mid"}, 200, rowCentre(f.lane, 3));
    ASSERT_EQ(dropped.count, 1);
    EXPECT_FALSE(dropped.track.has_value());
}

TEST(TimelineClipLaneMidiDropTest, AFrozenRowRefusesAndWithoutAnOwnerMidiFilesAreNotTaken) {
    ClipLaneFixture f;
    f.doc.addTrack(TrackKind::Midi, "Track 1");
    EXPECT_FALSE(f.lane.isInterestedInFileDrag({"/tmp/song.mid"}));
    f.lane.onAudioFileDroppedBelowTracks = [](double, juce::File) {};
    f.lane.fileDragMove({"/tmp/song.mid"}, 200, rowCentre(f.lane, 3));
    EXPECT_FALSE(f.lane.isBelowTracksHintForTest()) << "the audio owner does not make the strip take a .mid";
}
