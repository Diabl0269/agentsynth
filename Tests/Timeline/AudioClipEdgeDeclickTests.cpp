// AudioClipEdgeDeclickTests.cpp
//
// The automatic ramp where an audio clip's edge cuts into its file (AudioClipEdgeDeclick.h): which edges get it (the
// snapshot plus synth::clipEdgeRamps), and what the Track Audio module then renders. The asset is a loud 200 Hz sine,
// and the trimmed edges land on its peak, so an edge without a ramp is a one-sample step of almost the full level.
// Without the ramp, a trimmed or split audio clip clicks at its edge.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Timeline/AudioClipEdgeDeclick.h"
#include "Timeline/AudioClipStreamer.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/OfflineTransportDriver.h"
#include "Transport/TransportService.h"
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

using synth::TimelineDoc;
using synth::TimelineSnapshot;
using synth::TrackKind;

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 512;
constexpr double kSecondsPerBeat = 0.5; // 120 bpm
constexpr int kBeat = 24000;
constexpr int kFileFrames = 8 * kBeat;
constexpr float kLevel = 0.8f;
constexpr int kPeriod = 240; // 200 Hz
// A quarter period past a whole number of periods: the trimmed edges cut the sine at its peak.
constexpr double kPeakStartSeconds = (100 * kPeriod + kPeriod / 4) / kRate;
constexpr const char* kUuid = "c1170000-0000-0000-0000-000000000001";
constexpr const char* kAsset = "Audio/sine.wav";

float sine(juce::int64 frame) {
    return kLevel * (float)std::sin(juce::MathConstants<double>::twoPi * (double)frame / (double)kPeriod);
}

struct Rig {
    juce::File root = juce::File::getSpecialLocation(juce::File::tempDirectory)
                          .getChildFile("agentsynth_edgedeclick_" + juce::Uuid().toString());
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    TimelineDoc doc;
    synth::TrackId track;

    Rig() {
        const auto file = root.getChildFile(kAsset);
        file.getParentDirectory().createDirectory();
        juce::AudioBuffer<float> audio(2, kFileFrames);
        for (int i = 0; i < kFileFrames; ++i)
            for (int ch = 0; ch < 2; ++ch)
                audio.setSample(ch, i, sine(i));
        juce::WavAudioFormat wav;
        std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
        std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 2, 32, {}, 0));
        stream.release();
        writer->writeFromAudioSampleBuffer(audio, 0, kFileFrames);
        writer.reset();

        engine.getAudioClipStreamer().setPrefetchPausedForTest(true);
        engine.initialise();
        const juce::String patch = juce::String(R"({"nodes": [{"id": 1, "type": "Track Audio", "uuid": ")") + kUuid +
                                   R"("}, {"id": 2, "type": "Audio Output"}], "connections": [
            {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 0}, {"src": 1, "srcPort": 1, "dst": 2, "dstPort": 1}]})";
        EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(juce::JSON::parse(patch), engine.getGraph(), true,
                                                           /*trusted=*/true));
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kRate, kBlock, 2);
        engine.getAudioClipStreamer().setAssetRoots(root, juce::File());
        track = doc.addTrack(TrackKind::Audio, "Audio 1");
        EXPECT_TRUE(doc.setTrackBinding(track, kUuid));
    }

    ~Rig() {
        engine.releaseFromHost();
        engine.shutdown();
        root.deleteRecursively();
    }

    synth::ClipId add(double startBeat, double lengthBeats, double sourceStartSeconds) {
        const auto clip = doc.addClip(track, startBeat, lengthBeats, "Clip");
        EXPECT_TRUE(doc.setClipAsset(clip, kAsset, sourceStartSeconds));
        return clip;
    }

    // `seconds` of the song from beat 0, the streamer filled after every block.
    juce::AudioBuffer<float> play(double seconds, bool ramps = true, double loopStart = 0.0, double loopEnd = 0.0) {
        synth::clipEdgeRampsEnabledForTest().store(ramps);
        auto& transport = engine.getTransport();
        transport.stop();
        transport.setLoop(loopStart, loopEnd > loopStart ? loopEnd : 4.0, loopEnd > loopStart);
        transport.locateBeat(loopStart);
        engine.publishTimeline(doc);
        engine.getAudioClipStreamer().pumpForTest();
        transport.play();
        auto out = driver->renderBlocks((int)std::ceil(seconds * kRate / kBlock),
                                        [this](const juce::AudioBuffer<float>&, const synth::BlockTimeInfo&) {
                                            engine.getAudioClipStreamer().pumpForTest();
                                        });
        transport.stop();
        driver->renderBlocks(1);
        synth::clipEdgeRampsEnabledForTest().store(true);
        return out;
    }

    // What the module would ramp for the `index`th clip of the published snapshot, at `bpm`.
    synth::ClipEdgeRamps ramps(int index, double bpm = 120.0) const {
        const auto snapshot = TimelineSnapshot::buildFrom(doc);
        return synth::clipEdgeRamps(snapshot->audioClips[(std::size_t)index], bpm, kRate, nullptr, kFileFrames);
    }
};

float largestStep(const juce::AudioBuffer<float>& audio, int from, int to) {
    float step = 0.0f;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        for (int i = std::max(1, from); i < std::min(to, audio.getNumSamples()); ++i)
            step = std::max(step, std::abs(audio.getSample(ch, i) - audio.getSample(ch, i - 1)));
    return step;
}

// One labelled listening file, only when AGENTSYNTH_EVIDENCE_DIR is set.
void writeEvidence(const juce::String& name, const juce::AudioBuffer<float>& audio) {
    const char* dir = std::getenv("AGENTSYNTH_EVIDENCE_DIR");
    if (dir == nullptr)
        return;
    const auto file = juce::File(dir).getChildFile(name);
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), kRate, 2, 24, {}, 0));
    if (writer == nullptr)
        return;
    stream.release();
    writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}

// Steady sine steps by 0.021 a sample; a ramped edge adds under 0.005.
constexpr float kClickFree = 0.03f;

} // namespace

TEST(AudioClipEdgeDeclickTest, ATrimmedStartAndEndRampInsteadOfClicking) {
    Rig rig;
    rig.add(1.0, 2.0, kPeakStartSeconds); // starts inside the file, ends well before its end

    const auto before = rig.play(2.0, false);
    const auto after = rig.play(2.0);
    const float startBefore = largestStep(before, kBeat - 200, kBeat + 200);
    const float endBefore = largestStep(before, 3 * kBeat - 200, 3 * kBeat + 200);
    const float startAfter = largestStep(after, kBeat - 200, kBeat + 400);
    const float endAfter = largestStep(after, 3 * kBeat - 400, 3 * kBeat + 200);
    std::printf("[ TRIMMED EDGES ] before: start %.4f end %.4f; after: start %.4f end %.4f\n", (double)startBefore,
                (double)endBefore, (double)startAfter, (double)endAfter);
    writeEvidence("trimmed-sustain-before.wav", before);
    writeEvidence("trimmed-sustain-after.wav", after);

    EXPECT_GT(startBefore, 0.5f) << "positive control: the cut start is a click";
    EXPECT_GT(endBefore, 0.5f) << "positive control: the cut end is a click";
    EXPECT_LT(startAfter, kClickFree);
    EXPECT_LT(endAfter, kClickFree);
    // Only the ramp is touched.
    for (int i = kBeat + 200; i < 3 * kBeat - 200; ++i)
        ASSERT_EQ(after.getSample(0, i), before.getSample(0, i)) << i;
}

TEST(AudioClipEdgeDeclickTest, AnUntrimmedStartAndTheFilesOwnEndAreLeftAlone) {
    Rig rig;
    rig.add(0.0, 8.0, 0.0); // the whole file
    EXPECT_EQ(rig.ramps(0).inBeats, 0.0);
    EXPECT_EQ(rig.ramps(0).outBeats, 0.0);
}

TEST(AudioClipEdgeDeclickTest, TwoWholeFileClipsBackToBackAreLeftAlone) {
    Rig rig;
    rig.add(0.0, 8.0, 0.0);
    rig.add(8.0, 8.0, 0.0);
    for (int i = 0; i < 2; ++i) {
        EXPECT_EQ(rig.ramps(i).inBeats, 0.0) << i;
        EXPECT_EQ(rig.ramps(i).outBeats, 0.0) << i;
    }
}

TEST(AudioClipEdgeDeclickTest, AnUntouchedSplitNullsAgainstTheUnsplitClip) {
    Rig rig;
    rig.add(0.0, 4.0, kPeakStartSeconds);
    const auto whole = rig.play(2.5);
    // A second rig, so both renders start from a stream nothing has read yet.
    Rig cut;
    ASSERT_TRUE(cut.doc.splitClipAtTempo(cut.add(0.0, 4.0, kPeakStartSeconds), 1.5, kSecondsPerBeat).second.isValid());
    const auto split = cut.play(2.5);
    for (int i = 0; i < whole.getNumSamples(); ++i)
        ASSERT_EQ(split.getSample(0, i), whole.getSample(0, i)) << i;
    // The outer edges are still trimmed ones.
    EXPECT_GT(cut.ramps(0).inBeats, 0.0);
    EXPECT_EQ(cut.ramps(0).outBeats, 0.0);
    EXPECT_EQ(cut.ramps(1).inBeats, 0.0);
    EXPECT_GT(cut.ramps(1).outBeats, 0.0);
}

// The right half's place in the file is in seconds: at another tempo the left half no longer ends where it starts.
TEST(AudioClipEdgeDeclickTest, ASplitRampsOnceATempoChangeBreaksTheSeam) {
    Rig rig;
    const auto clip = rig.add(0.0, 4.0, 0.0);
    ASSERT_TRUE(rig.doc.splitClipAtTempo(clip, 2.0, kSecondsPerBeat).second.isValid());
    EXPECT_EQ(rig.ramps(1, 120.0).inBeats, 0.0);
    EXPECT_GT(rig.ramps(1, 100.0).inBeats, 0.0);
    EXPECT_GT(rig.ramps(0, 100.0).outBeats, 0.0);
}

TEST(AudioClipEdgeDeclickTest, ASplitMovedApartRampsBothCutEdges) {
    Rig rig;
    const auto clip = rig.add(0.0, 4.0, 0.0);
    // 1.0125 beats is 101.25 periods: the cut is on the sine's peak.
    const auto right = rig.doc.splitClipAtTempo(clip, 1.0125, kSecondsPerBeat).second;
    ASSERT_TRUE(rig.doc.moveClip(right, 2.0));
    const auto before = rig.play(1.5, false);
    const auto after = rig.play(1.5);
    const int leftEnd = (int)std::lround(1.0125 * kBeat);
    EXPECT_GT(largestStep(before, leftEnd - 200, leftEnd + 200), 0.5f) << "positive control";
    EXPECT_GT(largestStep(before, 2 * kBeat - 200, 2 * kBeat + 200), 0.5f) << "positive control";
    EXPECT_LT(largestStep(after, leftEnd - 400, leftEnd + 200), kClickFree);
    EXPECT_LT(largestStep(after, 2 * kBeat - 200, 2 * kBeat + 400), kClickFree);
}

TEST(AudioClipEdgeDeclickTest, ASeamWithADifferentGainRamps) {
    Rig rig;
    const auto clip = rig.add(0.0, 4.0, 0.0);
    const auto right = rig.doc.splitClipAtTempo(clip, 2.0, kSecondsPerBeat).second;
    ASSERT_TRUE(rig.doc.setClipGainDb(right, -6.0));
    EXPECT_GT(rig.ramps(0).outBeats, 0.0);
    EXPECT_GT(rig.ramps(1).inBeats, 0.0);
}

TEST(AudioClipEdgeDeclickTest, AMutedHalfLeavesTheOtherWithACutEdge) {
    Rig rig;
    const auto clip = rig.add(0.0, 4.0, 0.0);
    const auto right = rig.doc.splitClipAtTempo(clip, 2.0, kSecondsPerBeat).second;
    ASSERT_TRUE(rig.doc.setClipMuted(right, true));
    EXPECT_GT(rig.ramps(0).outBeats, 0.0);
}

// A clip that follows the song's tempo splits by its own beats, so its seam carries on at any tempo.
TEST(AudioClipEdgeDeclickTest, AWarpedSplitKeepsItsSeamAtAnyTempo) {
    Rig rig;
    const auto clip = rig.add(0.0, 4.0, 0.0);
    ASSERT_TRUE(rig.doc.setClipSourceBpm(clip, 120.0));
    ASSERT_TRUE(rig.doc.splitClip(clip, 2.0).second.isValid());
    for (const double bpm : {90.0, 120.0, 140.0}) {
        EXPECT_EQ(rig.ramps(0, bpm).outBeats, 0.0) << bpm;
        EXPECT_EQ(rig.ramps(1, bpm).inBeats, 0.0) << bpm;
    }
}

TEST(AudioClipEdgeDeclickTest, AStoredFadeOrACrossfadeIsNotStackedOn) {
    Rig rig;
    const auto faded = rig.add(0.0, 2.0, kPeakStartSeconds);
    ASSERT_TRUE(rig.doc.setClipFades(faded, 0.008, 0.008)); // what a rendered clip stores
    EXPECT_EQ(rig.ramps(0).inBeats, 0.0);
    EXPECT_EQ(rig.ramps(0).outBeats, 0.0);

    rig.add(4.0, 2.0, kPeakStartSeconds);
    rig.add(5.0, 2.0, kPeakStartSeconds); // overlaps the one before partway
    EXPECT_EQ(rig.ramps(1).outBeats, 0.0);
    EXPECT_EQ(rig.ramps(2).inBeats, 0.0);
    EXPECT_GT(rig.ramps(1).inBeats, 0.0);
    EXPECT_GT(rig.ramps(2).outBeats, 0.0);
}

TEST(AudioClipEdgeDeclickTest, AVeryShortClipSharesItsLengthBetweenTheRamps) {
    Rig rig;
    rig.add(0.0, 0.002, kPeakStartSeconds); // 1 ms
    const auto ramps = rig.ramps(0);
    EXPECT_GT(ramps.inBeats, 0.0);
    EXPECT_LE(ramps.inBeats + ramps.outBeats, 0.002 + 1.0e-12);
}

// The loop is short enough that the streamer still holds its start at the wrap: what is measured is the edges.
TEST(AudioClipEdgeDeclickTest, ALoopOverATrimmedClipWrapsWithoutAClick) {
    // The loop is the clip itself, half a period over a beat: it ends on the trough and wraps to the peak.
    constexpr double kLengthBeats = 1.005;
    const int wrap = kBeat + kPeriod / 2;
    const auto looped = [](bool ramps) {
        Rig rig;
        rig.add(1.0, kLengthBeats, kPeakStartSeconds);
        return rig.play(1.0, ramps, 1.0, 1.0 + kLengthBeats);
    };
    const auto before = looped(false);
    const auto after = looped(true);
    EXPECT_GT(largestStep(before, wrap - 200, wrap + 200), 0.5f) << "positive control";
    EXPECT_LT(largestStep(after, wrap - 400, wrap + 400), kClickFree);
    EXPECT_GT(after.getMagnitude(0, wrap + 200, 1000), 0.5f) << "the clip sounds again after the wrap";
}
