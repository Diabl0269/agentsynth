// FadeCurvePlaybackTests.cpp -- a bent fade plays the shared curve (synth::fadeCurveGain) through the real engine, a
// straight one plays the old linear ramp, and a crossfaded side plays straight. Also renders the evidence WAVs of a
// fade at curve -1, 0 and +1 when AGENTSYNTH_FADE_CURVE_RENDER_DIR names a folder (skipped otherwise).
#include "../AudioClipPlaybackRig.h"
#include "Timeline/FadeCurve.h"
#include <juce_audio_formats/juce_audio_formats.h>

using namespace audio_clip_rig;

namespace {

// A clip of a steady 0.5 on a 4-beat clip with a 2-beat fade in bent by `curve`, rendered from beat 0.
juce::AudioBuffer<float> renderBentFadeIn(double curve) {
    Fixture f;
    EXPECT_TRUE(f.build(0.0, 4.0, 0));
    EXPECT_TRUE(writeWav(f.assetFile(), 6 * kBeatSamples, 2, kSampleRate, [](juce::int64, int) { return 0.5f; }));
    EXPECT_TRUE(f.doc.setClipFades(f.clipId, 2.0, 0.0));
    EXPECT_TRUE(f.doc.setClipFadeCurves(f.clipId, curve, 0.0));
    f.publishAndPump();
    EXPECT_TRUE(f.driver->getTransport().play());
    return f.render(3 * kBeatSamples / kBlockSize);
}

bool writeRenderWav(const juce::File& file, const juce::AudioBuffer<float>& buffer) {
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr || stream->failedToOpen())
        return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wav.createWriterFor(stream.get(), kSampleRate, (unsigned)buffer.getNumChannels(), 24, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    return writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
}

} // namespace

TEST(FadeCurvePlayback, ABentFadeInPlaysTheSharedCurveAndAStraightOneTheOldRamp) {
    for (const double curve : {-1.0, -0.4, 0.0, 0.6, 1.0}) {
        const auto out = renderBentFadeIn(curve);
        for (const double beat : {0.25, 0.5, 1.0, 1.5, 1.9}) {
            const double expected = 0.5 * synth::fadeCurveGain(beat / 2.0, curve);
            EXPECT_NEAR(out.getReadPointer(0)[sampleAt(beat)], expected, 2e-4) << "curve " << curve << " beat " << beat;
        }
        EXPECT_NEAR(out.getReadPointer(0)[sampleAt(2.5)], 0.5f, 1e-6f) << "full level after the fade";
    }
    // The null test through the engine: straight is exactly the linear ramp the engine always played.
    const auto straight = renderBentFadeIn(0.0);
    for (int i = 0; i < 2 * kBeatSamples; i += 997) {
        const float linear = 0.5f * (float)juce::jlimit(0.0, 1.0, ((double)i / kSamplesPerBeat) / 2.0);
        EXPECT_NEAR(straight.getReadPointer(0)[i], linear, 1e-4f) << i;
    }
}

TEST(FadeCurvePlayback, ACrossfadedJoinStaysAtUnityEvenWhenTheShorterOwnFadesAreBent) {
    Fixture f;
    ASSERT_TRUE(f.build(0.0, 4.0, 0));
    ASSERT_TRUE(writeWav(f.assetFile(), 8 * kBeatSamples, 2, kSampleRate, [](juce::int64, int) { return 1.0f; }));
    const auto second = f.doc.addClip(f.trackId, 2.0, 4.0, "Clip 2"); // overlaps beats 2 to 4
    ASSERT_TRUE(f.doc.setClipAsset(second, kAssetRef, 0.0));
    ASSERT_TRUE(f.doc.setClipFades(f.clipId, 0.0, 0.5));
    ASSERT_TRUE(f.doc.setClipFadeCurves(f.clipId, 0.0, 1.0));
    ASSERT_TRUE(f.doc.setClipFadeCurves(second, -1.0, 0.0));
    f.publishAndPump();
    ASSERT_TRUE(f.driver->getTransport().play());
    const auto out = f.render(300);
    for (const double beat : {2.25, 2.5, 3.0, 3.5, 3.9})
        EXPECT_NEAR(out.getReadPointer(0)[sampleAt(beat)], 1.0f, 1e-3f) << beat;
}

// Evidence renders for a listen check: a 220 Hz tone with a 1-beat fade in at curve -1, 0 and +1, and the three
// joined with 1.5 s of silence between. Skipped unless the folder is named.
TEST(FadeCurvePlayback, RendersTheEvidenceWavsWhenAskedTo) {
    const auto dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_FADE_CURVE_RENDER_DIR", {});
    if (dir.isEmpty())
        GTEST_SKIP() << "set AGENTSYNTH_FADE_CURVE_RENDER_DIR to write the WAVs";
    const juce::File out(dir);
    ASSERT_TRUE(out.createDirectory());
    const auto render = [](double curve) {
        Fixture f;
        EXPECT_TRUE(f.build(0.0, 4.0, 0));
        EXPECT_TRUE(writeWav(f.assetFile(), 5 * kBeatSamples, 2, kSampleRate, [](juce::int64 frame, int) {
            return 0.5f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * (double)frame / kSampleRate);
        }));
        EXPECT_TRUE(f.doc.setClipFades(f.clipId, 1.0, 0.25));
        EXPECT_TRUE(f.doc.setClipFadeCurves(f.clipId, curve, 0.0));
        f.publishAndPump();
        EXPECT_TRUE(f.driver->getTransport().play());
        return f.render(4 * kBeatSamples / kBlockSize);
    };
    const int gap = (int)(1.5 * kSampleRate);
    juce::AudioBuffer<float> joined(2, 0);
    for (const auto& [curve, name] : {std::pair{-1.0, "fade-curve-minus1.wav"}, std::pair{0.0, "fade-curve-0.wav"},
                                      std::pair{1.0, "fade-curve-plus1.wav"}}) {
        const auto one = render(curve);
        ASSERT_TRUE(writeRenderWav(out.getChildFile(name), one));
        const int at = joined.getNumSamples();
        const int extra = (at > 0 ? gap : 0) + one.getNumSamples();
        joined.setSize(2, at + extra, true, true);
        for (int c = 0; c < 2; ++c)
            joined.copyFrom(c, at + (at > 0 ? gap : 0), one, c, 0, one.getNumSamples());
    }
    ASSERT_TRUE(writeRenderWav(out.getChildFile("fade-curves-ab.wav"), joined));
}
