// A looped audio clip longer than the streamer's ring: by the loop wrap the ring has slid past the clip's start, so
// without the held loop head the first block of every later pass is silence and the sound comes back mid-waveform,
// a click on every pass. Every later pass must render what the first pass rendered. AudioClipPlaybackTests.cpp
// covers the clip that fits in one ring.
// Regression test for FRO3118: a long looped audio clip clicked at every loop restart.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Timeline/AudioClipStreamer.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/OfflineTransportDriver.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>
#include <string>
#include <vector>

namespace {

constexpr double kLrRate = 48000.0;
constexpr int kLrBeat = 24000; // 120 BPM at 48 kHz
constexpr const char* kLrUuid = "c1180000-0000-0000-0000-000000000001";

struct LrCase {
    const char* name;
    double fileRate;
    double sourceBpm; // above 0 and not 120: the clip follows the tempo
    double loopStart; // beats; the loop ends at beat 8
    int block;        // 512 puts the wrap on a block edge, 441 inside a block
};

struct LrRig {
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("agentsynth_loopreturn_" + juce::Uuid().toString());
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    synth::TimelineDoc doc;
    std::unique_ptr<synth::OfflineTransportDriver> driver;

    ~LrRig() {
        if (driver) {
            engine.releaseFromHost();
            engine.shutdown();
        }
        root.deleteRecursively();
    }

    // Four seconds of a 220 Hz sine, longer than the ring holds at 48 kHz.
    bool writeSine(double fileRate) {
        const auto file = root.getChildFile("Audio/long.wav");
        file.getParentDirectory().createDirectory();
        juce::WavAudioFormat format;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        if (stream == nullptr)
            return false;
        std::unique_ptr<juce::AudioFormatWriter> writer(format.createWriterFor(stream.get(), fileRate, 1, 32, {}, 0));
        if (writer == nullptr)
            return false;
        stream.release();
        juce::AudioBuffer<float> buffer(1, (int)(4.0 * fileRate));
        for (int i = 0; i < buffer.getNumSamples(); ++i)
            buffer.setSample(0, i, 0.5f * (float)std::sin(juce::MathConstants<double>::twoPi * 220.0 * i / fileRate));
        return writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
    }

    bool build(const LrCase& c) {
        engine.getAudioClipStreamer().setPrefetchPausedForTest(true);
        if (!writeSine(c.fileRate))
            return false;
        engine.initialise();
        const juce::var patch = juce::JSON::parse(juce::String(R"({"nodes": [
            {"id": 1, "type": "Track Audio", "uuid": ")") +
                                                  kLrUuid + R"("},
            {"id": 2, "type": "Audio Output", "uuid": "c1180000-0000-0000-0000-000000000002"}],
            "connections": [{"src": 1, "srcPort": 0, "dst": 2, "dstPort": 0}]})");
        if (!synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true))
            return false;
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kLrRate, c.block, 2);
        engine.getAudioClipStreamer().setAssetRoots(root, juce::File());
        const auto track = doc.addTrack(synth::TrackKind::Audio, "Audio 1");
        if (!doc.setTrackBinding(track, kLrUuid))
            return false;
        const auto clip = doc.addClip(track, 0.0, 8.0, "Clip");
        if (!doc.setClipAsset(clip, "Audio/long.wav", 0.0))
            return false;
        if (c.sourceBpm > 0.0 && !doc.setClipSourceBpm(clip, c.sourceBpm))
            return false;
        engine.publishTimeline(doc);
        engine.getAudioClipStreamer().pumpForTest();
        return true;
    }
};

} // namespace

class AudioClipLoopReturn : public ::testing::TestWithParam<LrCase> {};

TEST_P(AudioClipLoopReturn, EveryPassOfALongClipStartsWithTheClip) {
    const auto c = GetParam();
    LrRig rig;
    ASSERT_TRUE(rig.build(c));
    auto& transport = rig.driver->getTransport();
    ASSERT_TRUE(transport.setLoop(c.loopStart, 8.0, true));
    ASSERT_TRUE(transport.locateBeat(c.loopStart));
    ASSERT_TRUE(transport.play());

    constexpr int kPasses = 3;
    const int loopSamples = (int)((8.0 - c.loopStart) * kLrBeat);
    std::vector<float> out;
    rig.driver->streamBlocks(kPasses * loopSamples / c.block + 1,
                             [&](const juce::AudioBuffer<float>& b, const synth::BlockTimeInfo&) {
                                 out.insert(out.end(), b.getReadPointer(0), b.getReadPointer(0) + b.getNumSamples());
                                 rig.engine.getAudioClipStreamer().pumpForTest();
                             });

    // The first quarter second after each wrap. A warped clip is compared by level: its stretch restarts at every
    // wrap, so the passes need not be the same sample for sample.
    constexpr int kWindow = 12000;
    for (int pass = 1; pass < kPasses; ++pass) {
        const float* now = out.data() + (size_t)pass * (size_t)loopSamples;
        if (c.sourceBpm > 0.0) {
            int quiet = 0;
            for (int start = 0; start < kWindow; start += 480) {
                float peak = 0.0f;
                for (int i = start; i < start + 480; ++i)
                    peak = std::max(peak, std::abs(now[i]));
                quiet += peak < 0.25f ? 1 : 0;
            }
            EXPECT_EQ(quiet, 0) << "pass " << pass << " dropped out after the wrap";
            continue;
        }
        int bad = 0, first = -1;
        for (int i = 0; i < kWindow; ++i)
            if (std::abs(now[i] - out[(size_t)i]) > 1.0e-4f) {
                first = bad == 0 ? i : first;
                ++bad;
            }
        EXPECT_EQ(bad, 0) << "pass " << pass << " differs from the first pass from sample " << first;
    }
}

INSTANTIATE_TEST_SUITE_P(EveryClip, AudioClipLoopReturn,
                         ::testing::Values(LrCase{"BlockEdge", 48000.0, 0.0, 0.0, 512},
                                           LrCase{"MidBlock", 48000.0, 0.0, 0.0, 441},
                                           LrCase{"Resampled", 11025.0, 0.0, 0.0, 512},
                                           LrCase{"LoopStartsLater", 48000.0, 0.0, 2.0, 512},
                                           LrCase{"FollowsTempo", 48000.0, 100.0, 0.0, 512}),
                         [](const ::testing::TestParamInfo<LrCase>& info) { return std::string(info.param.name); });
