// Stretching an audio clip in a song whose tempo changes: the clip plays its old audio over the time the new span
// takes, so the ratio is between two durations, not between two beat lengths or at one average tempo.

#include "TimelineDocTestHelpers.h"

#include "Timeline/ClipSourceTime.h"
#include "Timeline/TimelineDoc/ClipEdgeSizing.h"
#include "Transport/TempoMap.h"

namespace {

// 4/4 at 120 bpm (0.5 s a beat), 60 bpm (1 s a beat) from bar 3, beat 8.
struct ChangingSong {
    synth::TempoMapData map;
    ChangingSong() {
        synth::TempoChangeList changes;
        changes.items[0].bar = 2;
        changes.items[0].bpm = 60.0;
        changes.count = 1;
        map.rebuild(120.0, 4, 4, changes);
    }
    synth::SongTempo song() const { return {0.5, &map}; }
};

ClipId audioClipAt(TimelineDoc& doc, double start, double length) {
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, start, length, "take");
    EXPECT_TRUE(doc.setClipAsset(clip, "Audio/take.wav", 1.0));
    return clip;
}

} // namespace

TEST_F(TimelineDocTest, ARightEdgeStretchAcrossATempoChangeMeasuresBothSpansInSeconds) {
    const ChangingSong tempo;
    const auto clip = audioClipAt(doc, 4.0, 4.0); // [4, 8): 2 s

    const auto window = synth::audioStretchWindow(*doc.getClip(clip), 4.0, 8.0, tempo.song()); // [4, 12): 6 s
    ASSERT_TRUE(window.has_value());
    EXPECT_DOUBLE_EQ(window->startSeconds, 1.0);
    EXPECT_NEAR(window->lengthSeconds, 2.0, 1e-9);
    EXPECT_NEAR(window->tempoRatio, 2.0 / 6.0, 1e-9);
    EXPECT_NEAR(synth::stretchShareOfOriginal(*doc.getClip(clip), 4.0, 8.0, tempo.song()), 3.0, 1e-9);
}

TEST_F(TimelineDocTest, ALeftEdgeStretchAcrossATempoChangeMeasuresTheOldSpanWhereItWas) {
    const ChangingSong tempo;
    const auto clip = audioClipAt(doc, 8.0, 4.0); // [8, 12): 4 s

    const auto window = synth::audioStretchWindow(*doc.getClip(clip), 4.0, 8.0, tempo.song()); // [4, 12): 6 s
    ASSERT_TRUE(window.has_value());
    EXPECT_NEAR(window->lengthSeconds, 4.0, 1e-9);
    EXPECT_NEAR(window->tempoRatio, 4.0 / 6.0, 1e-9);
    EXPECT_NEAR(synth::stretchShareOfOriginal(*doc.getClip(clip), 4.0, 8.0, tempo.song()), 1.5, 1e-9);
}

TEST_F(TimelineDocTest, ASecondStretchAcrossATempoChangeReadsTheOriginalByTime) {
    const ChangingSong tempo;
    const auto clip = audioClipAt(doc, 4.0, 4.0); // 2 s showing 1 s of the original (ratio 0.5)
    ASSERT_TRUE(doc.setClipStretchOrigin(clip, Clip::StretchOrigin{"Audio/loop.wav", 3.0, 0.5}));

    const auto window = synth::audioStretchWindow(*doc.getClip(clip), 4.0, 8.0, tempo.song()); // 6 s
    ASSERT_TRUE(window.has_value());
    EXPECT_EQ(window->sourceRef, "Audio/loop.wav");
    EXPECT_NEAR(window->startSeconds, 3.5, 1e-9);
    EXPECT_NEAR(window->lengthSeconds, 1.0, 1e-9);
    EXPECT_NEAR(window->tempoRatio, 1.0 / 6.0, 1e-9);
    EXPECT_NEAR(synth::stretchShareOfOriginal(*doc.getClip(clip), 4.0, 8.0, tempo.song()), 6.0, 1e-9)
        << "the readout is the status bar's percent, 100 / tempoRatio";
}

TEST_F(TimelineDocTest, StretchingAcrossATempoChangeBackToTheOriginalDurationNeedsNoRender) {
    const ChangingSong tempo;
    const auto clip = audioClipAt(doc, 4.0, 4.0); // 2 s showing 6 s of the original
    ASSERT_TRUE(doc.setClipStretchOrigin(clip, Clip::StretchOrigin{"Audio/loop.wav", 0.0, 3.0}));

    const auto window = synth::audioStretchWindow(*doc.getClip(clip), 4.0, 8.0, tempo.song()); // 6 s again
    ASSERT_TRUE(window.has_value());
    EXPECT_TRUE(window->backToOriginal);
    EXPECT_NEAR(synth::stretchShareOfOriginal(*doc.getClip(clip), 4.0, 8.0, tempo.song()), 1.0, 1e-9);
}

TEST_F(TimelineDocTest, AStretchAcrossATempoChangeKeepsTheFadesOnTheSameShareOfTheAudio) {
    const ChangingSong tempo;
    const auto clip = audioClipAt(doc, 4.0, 4.0);
    ASSERT_TRUE(doc.setClipFades(clip, 2.0, 1.0)); // half and a quarter of the audio

    ASSERT_TRUE(synth::applyAudioClipStretch(doc, clip, 4.0, 8.0, "Audio/copy.wav", 0.0, std::nullopt, tempo.song()));
    // 6 s now. Half is 3 s: 2 s to beat 8, then 1 more beat. A quarter is the last 1.5 s, 1.5 beats at 60 bpm.
    EXPECT_NEAR(doc.getClip(clip)->fadeInBeats, 5.0, 1e-9);
    EXPECT_NEAR(doc.getClip(clip)->fadeOutBeats, 1.5, 1e-9);
}

TEST_F(TimelineDocTest, AMidiClipsStretchShareStaysItsBeatRatio) {
    const ChangingSong tempo;
    const auto midi = doc.addClip(doc.addTrack(TrackKind::Midi, "M"), 4.0, 4.0, "m");
    EXPECT_DOUBLE_EQ(synth::stretchShareOfOriginal(*doc.getClip(midi), 4.0, 8.0, tempo.song()), 2.0);
}
