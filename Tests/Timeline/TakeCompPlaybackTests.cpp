// Take comping through the real playback path: two takes with opposite DC levels, a swipe that picks the other take
// for one stretch, and the offline render of the composite. Each stretch must carry its picked take's level and no
// seam may step (a butt join of +0.5 and -0.5 steps by a whole 1.0; the overlap crossfade passes through zero over a
// few milliseconds).
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Timeline/AudioClipStreamer.h"
#include "Timeline/TakeComp.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/OfflineTransportDriver.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

namespace {
constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
constexpr double kSamplesPerBeat = 24000.0; // 120 BPM
constexpr double kSecondsPerBeat = 0.5;
constexpr const char* kUuid = "c1170000-0000-0000-0000-000000000011";

bool writeDc(const juce::File& file, juce::int64 frames, float level) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr || stream->failedToOpen())
        return false;
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 2, 32, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    juce::AudioBuffer<float> chunk(2, 8192);
    for (int c = 0; c < 2; ++c)
        juce::FloatVectorOperations::fill(chunk.getWritePointer(c), level, 8192);
    for (juce::int64 done = 0; done < frames; done += 8192)
        if (!writer->writeFromAudioSampleBuffer(chunk, 0, (int)std::min<juce::int64>(8192, frames - done)))
            return false;
    return true;
}

struct Rig {
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("agentsynth_takecomp_" + juce::Uuid().toString());
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    synth::TimelineDoc doc;
    synth::TrackId track;

    bool build() {
        dir.createDirectory();
        if (!writeDc(dir.getChildFile("Audio/a.wav"), 10 * (juce::int64)kSamplesPerBeat, 0.5f) ||
            !writeDc(dir.getChildFile("Audio/b.wav"), 10 * (juce::int64)kSamplesPerBeat, -0.5f))
            return false;
        engine.getAudioClipStreamer().setPrefetchPausedForTest(true);
        engine.initialise();
        const juce::var patch = juce::JSON::parse(juce::String(R"({"nodes":[
            {"id":1,"type":"Track Audio","uuid":")") +
                                                  kUuid + R"("},
            {"id":2,"type":"Audio Output","uuid":"c1170000-0000-0000-0000-000000000012"}],
            "connections":[{"src":1,"srcPort":0,"dst":2,"dstPort":0},{"src":1,"srcPort":1,"dst":2,"dstPort":1}]})");
        if (!synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true))
            return false;
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kRate, kBlock, 2);
        engine.getAudioClipStreamer().setAssetRoots(dir, juce::File());
        track = doc.addTrack(synth::TrackKind::Audio, "Audio 1");
        return doc.setTrackBinding(track, kUuid);
    }
    ~Rig() {
        if (driver) {
            engine.releaseFromHost();
            engine.shutdown();
        }
        dir.deleteRecursively();
    }
    juce::AudioBuffer<float> renderBeats(double beats) {
        engine.publishTimeline(doc);
        engine.getAudioClipStreamer().pumpForTest();
        driver->getTransport().play();
        return driver->renderBlocks((int)std::ceil(beats * kSamplesPerBeat / kBlock),
                                    [this](const juce::AudioBuffer<float>&, const synth::BlockTimeInfo&) {
                                        engine.getAudioClipStreamer().pumpForTest();
                                    });
    }
};

float at(const juce::AudioBuffer<float>& b, double beat) { return b.getReadPointer(0)[(int)(beat * kSamplesPerBeat)]; }
} // namespace

TEST(TakeCompPlaybackTest, TheCompositePlaysEachPickedTakeWithNoStepAtTheSeams) {
    Rig rig;
    ASSERT_TRUE(rig.build());
    std::vector<synth::Take> takes(2);
    takes[0] = {"Audio/a.wav", 0.0, 0.0, 8.0, "Take 1"};
    takes[1] = {"Audio/b.wav", 0.0, 0.0, 8.0, "Take 2"};
    const int setId = synth::addTakeSet(rig.doc, rig.track, takes, kSecondsPerBeat);
    ASSERT_GT(setId, 0);
    ASSERT_TRUE(synth::swipeTakeComp(rig.doc, rig.track, setId, 2.0, 4.0, 0, kSecondsPerBeat));

    const auto out = rig.renderBeats(8.0);
    EXPECT_NEAR(at(out, 1.0), -0.5f, 1e-4f) << "before the swipe: the later take";
    EXPECT_NEAR(at(out, 3.0), 0.5f, 1e-4f) << "the swiped stretch: the first take";
    EXPECT_NEAR(at(out, 6.0), -0.5f, 1e-4f) << "after the swipe: the later take again";

    float worstStep = 0.0f;
    const float* l = out.getReadPointer(0);
    for (int i = 1; i < (int)(8.0 * kSamplesPerBeat); ++i)
        worstStep = std::max(worstStep, std::abs(l[i] - l[i - 1]));
    EXPECT_LT(worstStep, 0.01f) << "a seam is a crossfade of a few milliseconds, never a jump";
}

TEST(TakeCompPlaybackTest, AButtJoinedCompositeWouldStep) {
    // Guards the assertion above: the same two stretches laid end to end without the overlap step by 1.0.
    Rig rig;
    ASSERT_TRUE(rig.build());
    const auto first = rig.doc.addClip(rig.track, 0.0, 2.0, "A");
    const auto second = rig.doc.addClip(rig.track, 2.0, 2.0, "B");
    ASSERT_TRUE(rig.doc.setClipAsset(first, "Audio/a.wav", 0.0));
    ASSERT_TRUE(rig.doc.setClipAsset(second, "Audio/b.wav", 1.0));
    const auto out = rig.renderBeats(4.0);
    float worstStep = 0.0f;
    const float* l = out.getReadPointer(0);
    for (int i = 1; i < (int)(4.0 * kSamplesPerBeat); ++i)
        worstStep = std::max(worstStep, std::abs(l[i] - l[i - 1]));
    EXPECT_GT(worstStep, 0.9f);
}
