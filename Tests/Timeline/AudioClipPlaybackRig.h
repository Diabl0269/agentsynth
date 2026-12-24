#pragma once

// AudioClipPlaybackRig.h -- a hosted engine playing one audio clip from a temp bundle, and the sample checks over what
// it renders; shared by the clip playback tests and the audio clip editor's. Not registered in Tests/CMakeLists.txt.

#include "AI/AIProvider.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponent.h"
#include "Modules/TimelineAudioSourceModule.h"
#include "Timeline/AudioClipStreamer.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/OfflineTransportDriver.h"
#include "UI/Graph/CableColour.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include "UserSettings.h"
#include <cmath>
#include <cstring>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>
#include <memory>

namespace audio_clip_rig {

using synth::AudioClipStreamer;
using synth::TimelineDoc;
using synth::TimelineSnapshot;
using synth::TrackKind;

constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 512;
constexpr int kBeatSamples = 24000; // 120 BPM at 48 kHz
constexpr double kSamplesPerBeat = 24000.0;

constexpr const char* kTrackAudioUuid = "c1170000-0000-0000-0000-000000000001";
constexpr const char* kAssetRef = "Audio/clip.wav";

// The source signal. `n / 65536` is exactly representable as a float, so a 32-bit float WAV
// round-trips it bit for bit and every assertion below can use plain equality. The period is long
// enough that no test window is ambiguous about WHERE in the file it came from.
constexpr int kSourcePeriod = 65536;

inline float sourceSample(juce::int64 frame, int channel) {
    const float value = (float)(frame % kSourcePeriod) / (float)kSourcePeriod;
    return channel == 0 ? value : -value;
}

struct ScopedTempDir {
    // Unique per instance: CI runs the suite as parallel shard processes, and a fixed name let two
    // shards wipe each other's files mid-test.
    explicit ScopedTempDir(const juce::String& name)
        : dir(juce::File::getSpecialLocation(juce::File::tempDirectory)
                  .getChildFile(name + "_" + juce::Uuid().toString())) {
        dir.deleteRecursively();
        dir.createDirectory();
    }
    ~ScopedTempDir() { dir.deleteRecursively(); }

    juce::File dir;
};

/** Writes a 32-bit float WAV of `numFrames` frames. `generator` is called per (frame, channel).
 *  Written in chunks so even a minute-long file costs one small buffer. */
inline bool writeWav(const juce::File& file, juce::int64 numFrames, int numChannels, double sampleRate,
                     const std::function<float(juce::int64, int)>& generator) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();

    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr || stream->failedToOpen())
        return false;

    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::AudioFormatWriter> writer(
        wavFormat.createWriterFor(stream.get(), sampleRate, (unsigned int)numChannels, 32, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();

    constexpr int kChunk = 8192;
    juce::AudioBuffer<float> chunk(numChannels, kChunk);
    juce::int64 written = 0;
    while (written < numFrames) {
        const int n = (int)std::min<juce::int64>(kChunk, numFrames - written);
        for (int channel = 0; channel < numChannels; ++channel)
            for (int i = 0; i < n; ++i)
                chunk.getWritePointer(channel)[i] = generator(written + i, channel);
        if (!writer->writeFromAudioSampleBuffer(chunk, 0, n))
            return false;
        written += n;
    }
    writer.reset(); // finalises the header
    return true;
}

inline bool writeSourceWav(const juce::File& file, juce::int64 numFrames, int numChannels = 2,
                           double sampleRate = kSampleRate) {
    return writeWav(file, numFrames, numChannels, sampleRate,
                    [](juce::int64 frame, int channel) { return sourceSample(frame, channel); });
}

inline juce::String buildPatchJson() {
    return juce::String(R"({
        "nodes": [
            {"id": 1, "type": "Track Audio",  "uuid": ")") +
           kTrackAudioUuid + R"("},
            {"id": 2, "type": "Audio Output", "uuid": "c1170000-0000-0000-0000-000000000002"}
        ],
        "connections": [
            {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 0},
            {"src": 1, "srcPort": 1, "dst": 2, "dstPort": 1}
        ]
    })";
}

inline int sampleAt(double beat) { return (int)std::llround(beat * kSamplesPerBeat); }

/** The rig every playback test uses: a hosted engine whose graph is Track Audio -> Audio Output, a
 *  temp "bundle root" with one asset in it, and a one-track/one-clip document bound to the node.
 *  The streamer's prefetch thread is paused from the outset — pump() is the only thing that ever
 *  fills a ring here. */
struct Fixture {
    ScopedTempDir bundle{"agentsynth_clipplayback"};
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    TimelineDoc doc;
    synth::TrackId trackId;
    synth::ClipId clipId;

    juce::File assetFile() const { return bundle.dir.getChildFile(kAssetRef); }

    AudioClipStreamer& streamer() { return engine.getAudioClipStreamer(); }

    /** @param sourceFrames  length of the WAV written into the bundle (0 = write none) */
    bool build(double clipStartBeat = 0.0, double clipLengthBeats = 2.0, juce::int64 sourceFrames = 4 * kBeatSamples,
               int sourceChannels = 2, double sourceRate = kSampleRate) {
        engine.getAudioClipStreamer().setPrefetchPausedForTest(true);

        if (sourceFrames > 0 && !writeSourceWav(assetFile(), sourceFrames, sourceChannels, sourceRate))
            return false;

        engine.initialise();

        const juce::var patch = juce::JSON::parse(buildPatchJson());
        if (!patch.isObject())
            return false;
        if (!synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), /*clearExisting=*/true,
                                                    /*trusted=*/true))
            return false;

        // After the graph is built: the ctor calls prepareForHost on the nodes just created.
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kSampleRate, kBlockSize, 2);

        // The bundle root is a plain directory here (not a real .agsproj) — the streamer only ever
        // resolves refs against whatever roots it is handed, which is exactly what makes it
        // testable without a project on disk.
        engine.getAudioClipStreamer().setAssetRoots(bundle.dir, juce::File());

        trackId = doc.addTrack(TrackKind::Audio, "Audio 1");
        if (!doc.setTrackBinding(trackId, kTrackAudioUuid))
            return false;
        clipId = doc.addClip(trackId, clipStartBeat, clipLengthBeats, "Clip");
        if (!clipId.isValid())
            return false;
        return doc.setClipAsset(clipId, kAssetRef, 0.0);
    }

    /** Publishes the document (which also syncs the streamer) and fills every ring. */
    void publishAndPump() {
        engine.publishTimeline(doc);
        engine.getAudioClipStreamer().pumpForTest();
    }

    /** Renders `numBlocks` blocks, running a full prefetch pass after each one — the deterministic
     *  stand-in for the background thread. */
    juce::AudioBuffer<float> render(int numBlocks) {
        return driver->renderBlocks(numBlocks, [this](const juce::AudioBuffer<float>&, const synth::BlockTimeInfo&) {
            engine.getAudioClipStreamer().pumpForTest();
        });
    }

    /** Renders without pumping at all — for pinning what a not-yet-filled ring sounds like. */
    juce::AudioBuffer<float> renderWithoutPumping(int numBlocks) { return driver->renderBlocks(numBlocks); }

    TimelineAudioSourceModule* findTrackAudio() {
        for (auto* node : engine.getGraph().getNodes())
            if (auto* t = dynamic_cast<TimelineAudioSourceModule*>(node->getProcessor()))
                return t;
        return nullptr;
    }

    ~Fixture() {
        if (driver) {
            engine.releaseFromHost();
            engine.shutdown();
        }
    }
};

/** Samples where `rendered` differs from `expected(i)` by more than `tolerance`, on one channel. */
inline int countMismatches(const juce::AudioBuffer<float>& rendered, int channel,
                           const std::function<float(int)>& expected, float tolerance, int* firstBadIndex = nullptr) {
    int bad = 0;
    const float* data = rendered.getReadPointer(channel);
    for (int i = 0; i < rendered.getNumSamples(); ++i) {
        if (std::abs(data[i] - expected(i)) > tolerance) {
            if (bad == 0 && firstBadIndex != nullptr)
                *firstBadIndex = i;
            ++bad;
        }
    }
    return bad;
}

inline bool isExactlySilent(const juce::AudioBuffer<float>& buffer, int channel, int start, int end) {
    const float* data = buffer.getReadPointer(channel);
    for (int i = start; i < end && i < buffer.getNumSamples(); ++i)
        if (data[i] != 0.0f)
            return false;
    return true;
}

} // namespace audio_clip_rig
