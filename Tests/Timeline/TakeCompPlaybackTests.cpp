// Take comping through the real playback path: two takes with opposite DC levels, a swipe that picks the other take
// for one stretch, and the offline render of the composite. Each stretch must carry its picked take's level and no
// seam may step (a butt join of +0.5 and -0.5 steps by a whole 1.0; the overlap crossfade passes through zero over a
// few milliseconds).
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Timeline/AudioClipEdgeDeclick.h"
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

// `level` throughout, or up to frame `stepAt` and `stepTo` from there on: a note that starts on the beat.
bool writeDc(const juce::File& file, juce::int64 frames, float level, juce::int64 stepAt = 0, float stepTo = 0.0f) {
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
    for (juce::int64 done = 0; done < frames; done += 8192) {
        for (int i = 0; stepAt > 0 && i < 8192; ++i)
            for (int c = 0; c < 2; ++c)
                chunk.setSample(c, i, done + i < stepAt ? level : stepTo);
        if (!writer->writeFromAudioSampleBuffer(chunk, 0, (int)std::min<juce::int64>(8192, frames - done)))
            return false;
    }
    return true;
}

struct Rig {
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("agentsynth_takecomp_" + juce::Uuid().toString());
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    synth::TimelineDoc doc;
    synth::TrackId track;
    int block = kBlock;

    bool build() {
        dir.createDirectory();
        if (!writeDc(dir.getChildFile("Audio/a.wav"), 10 * (juce::int64)kSamplesPerBeat, 0.5f) ||
            !writeDc(dir.getChildFile("Audio/b.wav"), 10 * (juce::int64)kSamplesPerBeat, -0.5f) ||
            !writeDc(dir.getChildFile("Audio/c.wav"), 10 * (juce::int64)kSamplesPerBeat, 0.25f))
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
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kRate, block, 2);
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
        return driver->renderBlocks((int)std::ceil(beats * kSamplesPerBeat / block),
                                    [this](const juce::AudioBuffer<float>&, const synth::BlockTimeInfo&) {
                                        engine.getAudioClipStreamer().pumpForTest();
                                    });
    }
};

synth::TakeLaneId laneOf(const Rig& rig, int lane) {
    return rig.doc.getTrack(rig.track)->takeLanes.at((size_t)lane).id;
}

float at(const juce::AudioBuffer<float>& b, double beat) { return b.getReadPointer(0)[(int)(beat * kSamplesPerBeat)]; }
} // namespace

TEST(TakeCompPlaybackTest, TheCompositePlaysEachPickedTakeWithNoStepAtTheSeams) {
    Rig rig;
    ASSERT_TRUE(rig.build());
    std::vector<synth::Take> takes(2);
    takes[0] = {"Audio/a.wav", 0.0, 0.0, 8.0, "Take 1"};
    takes[1] = {"Audio/b.wav", 0.0, 0.0, 8.0, "Take 2"};
    ASSERT_TRUE(synth::addTakes(rig.doc, rig.track, takes, {kSecondsPerBeat}));
    ASSERT_TRUE(rig.doc.compTakeLane(laneOf(rig, 0), 2.0, 4.0, kSecondsPerBeat));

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
    synth::clipEdgeRampsEnabledForTest() = false; // the raw step, without the automatic edge ramps
    const auto out = rig.renderBeats(4.0);
    synth::clipEdgeRampsEnabledForTest() = true;
    float worstStep = 0.0f;
    const float* l = out.getReadPointer(0);
    for (int i = 1; i < (int)(4.0 * kSamplesPerBeat); ++i)
        worstStep = std::max(worstStep, std::abs(l[i] - l[i - 1]));
    EXPECT_GT(worstStep, 0.9f);
}

// Regression test for FRO3594: where a take handed over on a beat, the start of its own next note leaked past the cut
// and the next take's first note came in at half level.
TEST(TakeCompPlaybackTest, PastASeamOnlyTheNextTakeSoundsAtFullLevelAlsoAfterALoopWrap) {
    for (const int block : {64, 128, kBlock}) {
        SCOPED_TRACE(block);
        Rig rig;
        rig.block = block;
        ASSERT_TRUE(rig.build());
        const auto beat = (juce::int64)kSamplesPerBeat;
        ASSERT_TRUE(writeDc(rig.dir.getChildFile("Audio/plucks.wav"), 10 * beat, 0.0f, 2 * beat, 0.8f));
        ASSERT_TRUE(writeDc(rig.dir.getChildFile("Audio/keys.wav"), 10 * beat, 0.0f, 2 * beat, -0.3f));
        const std::vector<synth::Take> takes{{"Audio/plucks.wav", 0.0, 0.0, 4.0, {}},
                                             {"Audio/keys.wav", 0.0, 0.0, 4.0, {}}};
        ASSERT_TRUE(synth::addTakes(rig.doc, rig.track, takes, {kSecondsPerBeat}));
        ASSERT_TRUE(rig.doc.compTakeLane(laneOf(rig, 0), 0.0, 2.0, kSecondsPerBeat));
        ASSERT_TRUE(rig.driver->getTransport().setLoop(0.0, 4.0, true));
        const auto out = rig.renderBeats(8.0);
        for (const int pass : {0, 1}) {
            const float* l = out.getReadPointer(0) + pass * 4 * (int)beat;
            for (int i = 300; i < 2 * (int)beat - 2; ++i)
                ASSERT_NEAR(l[i], 0.0f, 1e-3f) << "before the cut, pass " << pass << " sample " << i;
            for (int i = 2; i < (int)beat; ++i)
                ASSERT_NEAR(l[2 * (int)beat + i], -0.3f, 1e-3f) << "past the cut, pass " << pass << " sample " << i;
        }
    }
}

TEST(TakeCompPlaybackTest, NoJoinAndNoLoopWrapOfACompSteps) {
    for (const int block : {64, 128, kBlock}) {
        SCOPED_TRACE(block);
        Rig rig;
        rig.block = block;
        ASSERT_TRUE(rig.build());
        // As a loop recording leaves them: each take starts inside its file, so the wrap cuts into sound on both sides.
        const std::vector<synth::Take> takes{
            {"Audio/a.wav", 0.5, 0.0, 4.0, {}}, {"Audio/b.wav", 0.5, 0.0, 4.0, {}}, {"Audio/c.wav", 0.5, 0.0, 4.0, {}}};
        ASSERT_TRUE(synth::addTakes(rig.doc, rig.track, takes, {kSecondsPerBeat}));
        ASSERT_TRUE(rig.doc.compTakeLane(laneOf(rig, 0), 1.0, 2.0, kSecondsPerBeat));
        ASSERT_TRUE(rig.doc.compTakeLane(laneOf(rig, 1), 2.0, 3.0, kSecondsPerBeat));
        ASSERT_TRUE(rig.driver->getTransport().setLoop(0.0, 4.0, true));
        const auto out = rig.renderBeats(12.0);
        const float* l = out.getReadPointer(0);
        for (int i = 1; i < (int)(12.0 * kSamplesPerBeat); ++i)
            ASSERT_LT(std::abs(l[i] - l[i - 1]), 0.01f) << "at beat " << i / kSamplesPerBeat;
    }
}

namespace {
// Three takes at -0.5/0.5/0.25 with take 1 swiped into beats 2-4, rendered after pressing take 2's solo `presses`
// times. A fresh rig each time: the transport starts from zero.
juce::AudioBuffer<float> renderThreeTakes(int presses) {
    Rig rig;
    EXPECT_TRUE(rig.build());
    std::vector<synth::Take> takes(3);
    takes[0] = {"Audio/a.wav", 0.0, 0.0, 8.0, "Take 1"};
    takes[1] = {"Audio/b.wav", 0.0, 0.0, 8.0, "Take 2"};
    takes[2] = {"Audio/c.wav", 0.0, 0.0, 8.0, "Take 3"};
    EXPECT_TRUE(synth::addTakes(rig.doc, rig.track, takes, {kSecondsPerBeat}));
    EXPECT_TRUE(rig.doc.compTakeLane(laneOf(rig, 0), 2.0, 4.0, kSecondsPerBeat));
    for (int i = 0; i < presses; ++i)
        EXPECT_TRUE(synth::toggleSoloLane(rig.doc, laneOf(rig, 1)));
    return rig.renderBeats(8.0);
}
} // namespace

TEST(TakeCompPlaybackTest, SoloingATakeRendersThatTakeAloneAndUnsoloingRendersTheCompositeAgain) {
    const auto composite = renderThreeTakes(0);
    EXPECT_NEAR(at(composite, 3.0), 0.5f, 1e-4f);
    EXPECT_NEAR(at(composite, 6.0), 0.25f, 1e-4f);

    // The null test: take 2 is a flat -0.5 over its whole span; the swipe and the other takes do not show.
    const auto soloed = renderThreeTakes(1);
    // (The take ends inside its file, so the last 4 ms are the automatic edge ramp.)
    for (int i = 0; i < (int)(8.0 * kSamplesPerBeat) - 192; i += 97)
        ASSERT_NEAR(soloed.getReadPointer(0)[i], -0.5f, 1e-4f) << "sample " << i;

    // Un-solo (solo, then press again) is the composite, sample for sample.
    const auto again = renderThreeTakes(2);
    for (int i = 0; i < (int)(8.0 * kSamplesPerBeat); i += 97)
        ASSERT_NEAR(again.getReadPointer(0)[i], composite.getReadPointer(0)[i], 1e-6f) << "sample " << i;
}

namespace {
void writeClip(const juce::File& file, const juce::AudioBuffer<float>& audio) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    ASSERT_NE(stream, nullptr);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 2, 24, {}, 0));
    ASSERT_NE(writer, nullptr);
    stream.release();
    ASSERT_TRUE(writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples()));
}

juce::AudioBuffer<float> renderFixtureTakes(const juce::File& fixtureAudio, bool solo2) {
    Rig rig;
    EXPECT_TRUE(rig.build());
    for (int i = 1; i <= 3; ++i)
        EXPECT_TRUE(fixtureAudio.getChildFile("take-" + juce::String(i) + ".wav")
                        .copyFileTo(rig.dir.getChildFile("Audio/take-" + juce::String(i) + ".wav")));
    std::vector<synth::Take> takes;
    for (int i = 1; i <= 3; ++i)
        takes.push_back({"Audio/take-" + juce::String(i) + ".wav", 0.0, 0.0, 8.0, {}});
    EXPECT_TRUE(synth::addTakes(rig.doc, rig.track, takes, {kSecondsPerBeat}));
    if (solo2)
        EXPECT_TRUE(synth::toggleSoloLane(rig.doc, laneOf(rig, 1)));
    return rig.renderBeats(8.0);
}
} // namespace

// Writes the listening clip for the solo feature: the composite of the take-comping-3 project's takes, 1.5 s of
// silence, then take 2 soloed. Runs only when AGENTSYNTH_TAKE_SOLO_AB_OUT (the WAV to write) and
// AGENTSYNTH_TAKE_SOLO_FIXTURE_AUDIO (that project's Audio folder) are set.
TEST(TakeCompPlaybackTest, WritesTheCompositeThenSoloedTakeListeningClipWhenAsked) {
    const auto out = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_TAKE_SOLO_AB_OUT", {});
    const auto audio = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_TAKE_SOLO_FIXTURE_AUDIO", {});
    if (out.isEmpty() || audio.isEmpty())
        GTEST_SKIP() << "set AGENTSYNTH_TAKE_SOLO_AB_OUT and AGENTSYNTH_TAKE_SOLO_FIXTURE_AUDIO to write the clip";
    const auto composite = renderFixtureTakes(juce::File(audio), false);
    const auto soloed = renderFixtureTakes(juce::File(audio), true);
    const int gap = (int)(1.5 * kRate);
    juce::AudioBuffer<float> all(2, composite.getNumSamples() + gap + soloed.getNumSamples());
    all.clear();
    for (int c = 0; c < 2; ++c) {
        all.copyFrom(c, 0, composite, c, 0, composite.getNumSamples());
        all.copyFrom(c, composite.getNumSamples() + gap, soloed, c, 0, soloed.getNumSamples());
    }
    writeClip(juce::File(out), all);
}

namespace {
// Two loops of a saved project's first track. `oldSeams` puts back the crossfades that ran on past the cut.
juce::AudioBuffer<float> renderSavedComp(const juce::File& project, bool oldSeams) {
    Rig rig;
    EXPECT_TRUE(rig.build());
    EXPECT_TRUE(project.getChildFile("Audio").copyDirectoryTo(rig.dir.getChildFile("Audio")));
    const auto saved = juce::JSON::parse(project.getChildFile("project.json"))["timeline"];
    EXPECT_TRUE(rig.doc.fromVar(saved));
    rig.track = rig.doc.getTracks().at(0).id;
    EXPECT_TRUE(rig.doc.setTrackBinding(rig.track, kUuid));
    const auto clips = rig.doc.getTrack(rig.track)->clips;
    for (size_t i = 0; oldSeams && i + 1 < clips.size(); ++i)
        EXPECT_TRUE(rig.doc.resizeClip(clips[i].id, clips[i].lengthBeats + synth::kCompCrossfadeBeats / 2.0));
    EXPECT_TRUE(rig.driver->getTransport().setLoop(0.0, 4.0, true));
    return rig.renderBeats(8.0);
}
} // namespace

// Writes before.wav and after.wav of a saved comp's joins. Runs only when AGENTSYNTH_COMP_SEAM_PROJECT (an .agsproj
// whose first track is the comp) and AGENTSYNTH_COMP_SEAM_OUT (a folder) are set.
TEST(TakeCompPlaybackTest, WritesASavedCompWithItsOldAndNewSeamsWhenAsked) {
    const auto project = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_COMP_SEAM_PROJECT", {});
    const auto out = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_COMP_SEAM_OUT", {});
    if (project.isEmpty() || out.isEmpty())
        GTEST_SKIP() << "set AGENTSYNTH_COMP_SEAM_PROJECT and AGENTSYNTH_COMP_SEAM_OUT to write the clips";
    writeClip(juce::File(out).getChildFile("before.wav"), renderSavedComp(juce::File(project), true));
    writeClip(juce::File(out).getChildFile("after.wav"), renderSavedComp(juce::File(project), false));
}
