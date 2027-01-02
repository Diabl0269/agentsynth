// Offline renders of a song whose tempo or time signature changes part way: the metronome's clicks show where each
// beat actually sounds. The songs are loaded from their saved form, as a project is.
// Regression test for FRO2660: the whole song played at one tempo.

#include "AudioEngine/AudioEngine.h"
#include "Transport/Metronome.h"
#include "Transport/OfflineTransportDriver.h"
#include "Transport/TransportDoc.h"
#include <cmath>
#include <cstdlib>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <vector>

namespace {

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 441; // no beat of either tempo falls on a block edge by construction
constexpr float kOnsetThreshold = 0.02f;

struct Render {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;

    Render() {
        engine.initialise();
        engine.getGraph().clear();
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kSampleRate, kBlockSize, 2);
    }

    ~Render() {
        engine.releaseFromHost();
        engine.shutdown();
    }

    bool load(const juce::String& changesJson) {
        auto saved = synth::TransportDoc{}.toVar();
        saved.getDynamicObject()->setProperty("tempoChanges", juce::JSON::parse(changesJson));
        synth::TransportDoc doc;
        return doc.fromVar(saved) && engine.getTransport().applyDocumentState(doc);
    }

    juce::AudioBuffer<float> clicks(double toBeat) {
        engine.getMetronome().setEnabled(true);
        engine.getTransport().play();
        return driver->renderToBeat(toBeat);
    }
};

// Where each click starts: the first loud sample after a quiet stretch longer than a click.
std::vector<int> onsets(const juce::AudioBuffer<float>& audio) {
    std::vector<int> out;
    int lastLoud = -100000;
    for (int i = 0; i < audio.getNumSamples(); ++i) {
        if (std::abs(audio.getSample(0, i)) <= kOnsetThreshold)
            continue;
        if (i - lastLoud > 2000)
            out.push_back(i);
        lastLoud = i;
    }
    return out;
}

void writeIfAsked(const juce::AudioBuffer<float>& audio) {
    const char* path = std::getenv("AGENTSYNTH_TEMPO_PROOF_WAV");
    if (path == nullptr)
        return;
    const juce::File file{juce::String(path)};
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();
    juce::WavAudioFormat format;
    auto writer = format.createWriterFor(
        stream, juce::AudioFormatWriterOptions{}.withSampleRate(kSampleRate).withNumChannels(2).withBitsPerSample(16));
    if (writer != nullptr)
        writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}

} // namespace

TEST(TempoChangePlaybackTest, ATempoDropAtBarNineSlowsTheSongFromThereOn) {
    Render render;
    ASSERT_TRUE(render.load(R"([{"bar": 8, "bpm": 60}])"));
    const auto audio = render.clicks(44.0);
    writeIfAsked(audio);

    const auto at = onsets(audio);
    ASSERT_GE(at.size(), 42u);
    for (size_t beat = 1; beat < 32; ++beat)
        EXPECT_NEAR(at[beat] - at[beat - 1], 24000, 2) << "120 bpm before bar 9, beat " << beat;
    // The beat that lands on the change is placed inside its own block.
    EXPECT_NEAR(at[32] - at[31], 24000, kBlockSize);
    for (size_t beat = 34; beat < 42; ++beat)
        EXPECT_NEAR(at[beat] - at[beat - 1], 48000, 2) << "60 bpm from bar 9, beat " << beat;
    // 32 beats at half a second and 9 at a second.
    EXPECT_NEAR(at[41], 32 * 24000 + 9 * 48000, 2);
}

// The change is on beat 3 of bar 2: the clicks slow down from there, and the bar lines stay on every fourth beat.
TEST(TempoChangePlaybackTest, ATempoDropOnBeatThreeSlowsTheSongFromThatBeatAndKeepsTheDownbeats) {
    Render render;
    ASSERT_TRUE(render.load(R"([{"bar": 1, "bpm": 60, "offsetBeats": 2}])"));
    const auto audio = render.clicks(17.0);
    writeIfAsked(audio);

    const auto at = onsets(audio);
    ASSERT_GE(at.size(), 16u);
    const auto& map = render.engine.getTransport().getTempoMap();
    for (size_t beat = 0; beat < 16; ++beat)
        // The beat that lands on the change is placed inside its own block.
        EXPECT_NEAR(at[beat], map.secondsFromBeat((double)beat) * kSampleRate, beat == 6 ? kBlockSize : 2)
            << "beat " << beat;
    const auto loudness = [&](size_t beat) { return audio.getRMSLevel(0, at[beat], 48); };
    for (size_t downbeat : {4u, 8u, 12u})
        for (size_t other : {1u, 2u, 3u})
            EXPECT_GT(loudness(downbeat), 1.3f * loudness(downbeat + other)) << downbeat << " + " << other;
}

// A ramp from 120 to 60 over the first four bars: every click sounds where the integral of 60 / bpm puts its beat.
TEST(TempoChangePlaybackTest, ARampSlowsEveryBeatAsTheIntegralSays) {
    Render render;
    ASSERT_TRUE(render.load(R"([{"bar": 4, "bpm": 60, "ramp": true}])"));
    const auto audio = render.clicks(22.0);
    writeIfAsked(audio);

    const auto at = onsets(audio);
    ASSERT_GE(at.size(), 21u);
    const double k = -60.0 / 16.0; // bpm per beat
    for (size_t beat = 0; beat <= 16; ++beat) {
        const double seconds = 60.0 / k * std::log1p(k * (double)beat / 120.0);
        EXPECT_NEAR(at[beat], seconds * kSampleRate, 2) << "beat " << beat;
    }
    for (size_t beat = 17; beat < 21; ++beat)
        EXPECT_NEAR(at[beat] - at[beat - 1], 48000, 2) << "60 bpm after the ramp, beat " << beat;
}

TEST(TempoChangePlaybackTest, AMeterChangeMovesTheAccentedDownbeat) {
    Render render;
    ASSERT_TRUE(render.load(R"([{"bar": 1, "timeSigNum": 3, "timeSigDen": 4}])"));
    const auto audio = render.clicks(13.0);

    auto loudness = [&](int beat) { return audio.getRMSLevel(0, beat * 24000, 48); };
    // Bar 1 is beats 0..3; from beat 4 every third beat starts a bar.
    for (int downbeat : {4, 7, 10}) {
        EXPECT_GT(loudness(downbeat), 1.3f * loudness(downbeat + 1)) << downbeat;
        EXPECT_GT(loudness(downbeat), 1.3f * loudness(downbeat + 2)) << downbeat;
    }
}
