// The edge fades a rendered clip gets where it cuts a sounding signal
// (docs/timeline/render-to-audio.md#what-is-rendered).

#include "../UniqueTempDir.h"
#include "Timeline/RenderEdgeDeclick.h"
#include <cmath>
#include <gtest/gtest.h>
#include <memory>

namespace {

constexpr double kRate = 44100.0;

// A WAV of `seconds` of a 220 Hz sine at `amp`, optionally silent before `silentUntil`.
juce::File writeSine(const juce::String& name, double seconds, float amp, double silentUntil = 0.0) {
    const auto file = synth::test::uniqueTempFile(name);
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 2, 24, {}, 0));
    stream.release();
    const int count = (int)std::lround(seconds * kRate);
    juce::AudioBuffer<float> audio(2, count);
    for (int i = 0; i < count; ++i) {
        const double t = (double)i / kRate;
        const float v =
            t < silentUntil ? 0.0f : amp * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t);
        audio.setSample(0, i, v);
        audio.setSample(1, i, v);
    }
    writer->writeFromAudioSampleBuffer(audio, 0, count);
    writer.reset();
    return file;
}

const synth::TempoMapData kTempo(120.0, 4, 4);

} // namespace

TEST(RenderEdgeDeclickTest, AnEdgeThatCutsASoundingSignalGetsAFourMillisecondFade) {
    // At 120 bpm a 2-beat clip is 1 s; the sine crosses zero at both edges and is at full level 1 ms later.
    const auto file = writeSine("edge-loud.wav", 1.2, 0.5f);
    const auto fades = synth::measureRenderEdgeFades(file, kTempo, 4.0, 6.0, 0.1, 1.1);
    file.deleteFile();
    EXPECT_NEAR(fades.fadeInBeats, 0.008, 1e-9) << "4 ms at 120 bpm is 0.008 beat";
    EXPECT_NEAR(fades.fadeOutBeats, 0.008, 1e-9);
}

TEST(RenderEdgeDeclickTest, ASilentEdgeGetsNoFade) {
    const auto file = writeSine("edge-silent-start.wav", 1.2, 0.5f, 0.3);
    const auto fades = synth::measureRenderEdgeFades(file, kTempo, 0.0, 2.0, 0.0, 1.0);
    file.deleteFile();
    EXPECT_EQ(fades.fadeInBeats, 0.0) << "the file is silent around the clip's start";
    EXPECT_GT(fades.fadeOutBeats, 0.0);
}

TEST(RenderEdgeDeclickTest, ASignalBelowMinusSixtyDbfsIsSilentEnough) {
    const auto file = writeSine("edge-quiet.wav", 1.2, 0.0005f); // -66 dBFS
    const auto fades = synth::measureRenderEdgeFades(file, kTempo, 0.0, 2.0, 0.1, 1.1);
    file.deleteFile();
    EXPECT_EQ(fades.fadeInBeats, 0.0);
    EXPECT_EQ(fades.fadeOutBeats, 0.0);
}

TEST(RenderEdgeDeclickTest, SignalOutsideTheOneMillisecondWindowDoesNotCountAsTheEdge) {
    const auto file = writeSine("edge-near.wav", 1.2, 0.5f, 0.1 + 0.002); // starts 2 ms after the clip's start
    const auto fades = synth::measureRenderEdgeFades(file, kTempo, 0.0, 2.0, 0.1, 1.1);
    file.deleteFile();
    EXPECT_EQ(fades.fadeInBeats, 0.0);
}

TEST(RenderEdgeDeclickTest, TheFadeIsFourMillisecondsAtTheTempoOfItsEdge) {
    synth::TempoChangeList changes;
    changes.items[0].bar = 1; // from beat 4 on, 60 bpm: one second per beat
    changes.items[0].bpm = 60.0;
    changes.count = 1;
    const synth::TempoMapData tempo(120.0, 4, 4, changes);
    const auto file = writeSine("edge-tempo.wav", 1.2, 0.5f);
    const auto fades = synth::measureRenderEdgeFades(file, tempo, 2.0, 6.0, 0.1, 1.1);
    file.deleteFile();
    EXPECT_NEAR(fades.fadeInBeats, 0.008, 1e-9) << "at 120 bpm";
    EXPECT_NEAR(fades.fadeOutBeats, 0.004, 1e-9) << "at 60 bpm";
}

TEST(RenderEdgeDeclickTest, TwoFadesNeverOverlapOnAVeryShortClip) {
    const auto file = writeSine("edge-short.wav", 0.5, 0.5f);
    // 4 ms of clip, 0.008 beat: each fade is at most half of it.
    const auto fades = synth::measureRenderEdgeFades(file, kTempo, 0.0, 0.008, 0.1, 0.104);
    file.deleteFile();
    EXPECT_LE(fades.fadeInBeats + fades.fadeOutBeats, 0.008 + 1e-12);
}

TEST(RenderEdgeDeclickTest, AnUnreadableFileGivesNoFades) {
    const auto fades = synth::measureRenderEdgeFades(juce::File("/nonexistent/none.wav"), kTempo, 0.0, 2.0, 0.0, 1.0);
    EXPECT_EQ(fades.fadeInBeats, 0.0);
    EXPECT_EQ(fades.fadeOutBeats, 0.0);
}
