// Topic: the live stretch of an audio clip. One that follows the song's tempo (Clip::sourceBpm) keeps its musical
// length and its pitch at any song tempo; a pitch-shifted one (Clip::pitchSemitones) keeps its length and speed.

#include "../Engine/BounceExporter/BounceExporterTestHelpers.h"
#include "Timeline/AudioClipStreamer.h"
#include "Timeline/AudioClipWarp.h"
#include <cmath>
#include <cstdlib>
#include <functional>

namespace {

constexpr double kLowHz = 441.0;
constexpr double kHighHz = 882.0;
constexpr double kHalfSeconds = 1.0; // each tone; the file is 2 s, 4 beats at its own 120 BPM
constexpr float kAmplitude = 0.5f;
constexpr double kLoopBpm = 120.0;

/** A mono file at 48 kHz: kLowHz for kHalfSeconds, then kHighHz for kHalfSeconds. Where each tone sounds in a render
 *  shows where each half of the loop landed. */
bool writeTwoToneWav(const juce::File& file) {
    file.getParentDirectory().createDirectory();
    file.deleteFile();
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr || stream->failedToOpen())
        return false;
    juce::WavAudioFormat wavFormat;
    std::unique_ptr<juce::AudioFormatWriter> writer(wavFormat.createWriterFor(stream.get(), kSampleRate, 1, 32, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release();
    const int half = (int)std::llround(kHalfSeconds * kSampleRate);
    juce::AudioBuffer<float> buffer(1, half * 2);
    double phase = 0.0;
    for (int i = 0; i < half * 2; ++i) {
        buffer.setSample(0, i, kAmplitude * (float)std::sin(phase));
        phase += 2.0 * juce::MathConstants<double>::pi * (i < half ? kLowHz : kHighHz) / kSampleRate;
    }
    return writer->writeFromAudioSampleBuffer(buffer, 0, half * 2);
}

/** Frequency from the spacing of positive-going zero crossings in [begin, end). */
double estimateHz(const float* data, int begin, int end, double rate) {
    double first = -1.0;
    double last = -1.0;
    int crossings = 0;
    for (int i = std::max(1, begin + 1); i < end; ++i) {
        if (data[i - 1] < 0.0f && data[i] >= 0.0f) {
            const double t = (i - 1) + (double)(-data[i - 1]) / (double)(data[i] - data[i - 1]);
            if (crossings == 0)
                first = t;
            last = t;
            ++crossings;
        }
    }
    return crossings < 2 ? 0.0 : (crossings - 1) * rate / (last - first);
}

double rms(const float* data, int begin, int end) {
    double sum = 0.0;
    for (int i = begin; i < end; ++i)
        sum += (double)data[i] * data[i];
    return end > begin ? std::sqrt(sum / (end - begin)) : 0.0;
}

struct WarpRender {
    WavContents wav;
    int result = 0;
};

/** Bounces a 4-beat clip of the two-tone loop (sourceBpm `clipBpm`, 0 = plays at its own speed) at `songBpm`. */
WarpRender bounceLoopAt(double songBpm, double clipBpm, double clipLengthBeats = 4.0,
                        const std::function<void(TimelineDoc&, synth::ClipId)>& edit = {}) {
    AudioClipFixture f;
    WarpRender out;
    if (!f.build(/*pausePrefetch=*/true, 0.0, clipLengthBeats, kBeatSamples) ||
        !writeTwoToneWav(f.bundle.dir.getChildFile(kClipAssetRef)) || !f.doc.setClipSourceBpm(f.clipId, clipBpm))
        return out;
    if (edit)
        edit(f.doc, f.clipId);
    f.engine.publishTimeline(f.doc);
    f.engine.getTransport().setBpm(songBpm);

    ScopedTempFile file("agentsynth_clip_warp.wav");
    auto options = defaultOptions();
    options.endBeat = clipLengthBeats + 2.0;
    options.bitDepth = 32;
    const auto result = BounceExporter::bounce(f.engine, file.file, options);
    out.result = result.ok ? 1 : 0;
    out.wav = readWav(file.file);
    // A listening copy for a reviewer when asked for: the render is otherwise deleted with the temp file.
    if (const char* keep = std::getenv("AGENTSYNTH_KEEP_WARP_RENDERS"); keep != nullptr && *keep != 0)
        file.file.copyFileTo(juce::File(keep).getChildFile(
            "loop-120bpm-at-" + juce::String((int)songBpm) + "bpm-" + (clipBpm > 0.0 ? "follows" : "own-speed") +
            "-pitch" + juce::String(f.doc.getClip(f.clipId)->pitchSemitones) + ".wav"));
    return out;
}

} // namespace

TEST(AudioClipWarpTest, AtTwiceItsTempoTheLoopFillsItsBeatsInHalfTheTimeAtTheSamePitch) {
    // Regression test for FRO1393: a loop placed on a track did not follow a tempo change, so a faster song cut the
    // second half of the loop off the clip.
    const auto render = bounceLoopAt(240.0, kLoopBpm);
    ASSERT_EQ(render.result, 1);
    ASSERT_TRUE(render.wav.ok);
    const float* data = render.wav.audio.getReadPointer(0);
    const double rate = render.wav.sampleRate;
    // 4 beats at 240 BPM = 1 s: the low half in [0, 0.5) s and the high half in [0.5, 1.0) s.
    EXPECT_NEAR(estimateHz(data, (int)(0.1 * rate), (int)(0.4 * rate), rate), kLowHz, kLowHz * 0.01);
    EXPECT_NEAR(estimateHz(data, (int)(0.6 * rate), (int)(0.9 * rate), rate), kHighHz, kHighHz * 0.01);
    EXPECT_GT(rms(data, (int)(0.1 * rate), (int)(0.9 * rate)), 0.25);
    EXPECT_LT(rms(data, (int)(1.05 * rate), (int)(1.4 * rate)), 1.0e-3); // nothing past the clip's end
}

TEST(AudioClipWarpTest, AtHalfItsTempoTheLoopFillsItsBeatsWithNoGapAtTheSamePitch) {
    const auto render = bounceLoopAt(60.0, kLoopBpm);
    ASSERT_EQ(render.result, 1);
    ASSERT_TRUE(render.wav.ok);
    const float* data = render.wav.audio.getReadPointer(0);
    const double rate = render.wav.sampleRate;
    // 4 beats at 60 BPM = 4 s: the low half in [0, 2) s, the high half in [2, 4) s, sound to the end.
    EXPECT_NEAR(estimateHz(data, (int)(0.3 * rate), (int)(1.7 * rate), rate), kLowHz, kLowHz * 0.01);
    EXPECT_NEAR(estimateHz(data, (int)(2.3 * rate), (int)(3.7 * rate), rate), kHighHz, kHighHz * 0.01);
    EXPECT_GT(rms(data, (int)(3.6 * rate), (int)(3.9 * rate)), 0.25);
}

TEST(AudioClipWarpTest, AtItsOwnTempoTheLoopPlaysTheFileUntouched) {
    const auto render = bounceLoopAt(kLoopBpm, kLoopBpm);
    ASSERT_EQ(render.result, 1);
    ASSERT_TRUE(render.wav.ok);
    const float* data = render.wav.audio.getReadPointer(0);
    const double rate = render.wav.sampleRate;
    EXPECT_NEAR(estimateHz(data, (int)(0.1 * rate), (int)(0.9 * rate), rate), kLowHz, kLowHz * 0.002);
    EXPECT_NEAR(estimateHz(data, (int)(1.1 * rate), (int)(1.9 * rate), rate), kHighHz, kHighHz * 0.002);
}

TEST(AudioClipWarpTest, ARecordingStillPlaysAtItsOwnSpeed) {
    // sourceBpm 0: at 240 BPM the 4-beat clip is 1 s of the file, all of it the low tone.
    const auto render = bounceLoopAt(240.0, 0.0);
    ASSERT_EQ(render.result, 1);
    ASSERT_TRUE(render.wav.ok);
    const float* data = render.wav.audio.getReadPointer(0);
    const double rate = render.wav.sampleRate;
    EXPECT_NEAR(estimateHz(data, (int)(0.1 * rate), (int)(0.9 * rate), rate), kLowHz, kLowHz * 0.002);
}

TEST(AudioClipWarpTest, TheSourceFrameOfAClipThatFollowsTheTempoDependsOnTheBeatAlone) {
    // Beat 2 of a 120 BPM loop is 1 s into the file at any song tempo; a recording's frame follows the song's.
    for (const double songBpm : {60.0, 120.0, 240.0})
        EXPECT_EQ(synth::sourceFrameForClipBeat(0.0, 0.0, kLoopBpm, 2.0, songBpm, kSampleRate), 48000);
    EXPECT_EQ(synth::sourceFrameForClipBeat(0.0, 0.0, 0.0, 2.0, 240.0, kSampleRate), 24000);
}

TEST(AudioClipWarpTest, TheSnapshotCarriesTheClipsTempo) {
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, 4.0, "c");
    ASSERT_TRUE(doc.setClipAsset(clip, kClipAssetRef, 0.0));
    ASSERT_TRUE(doc.setClipSourceBpm(clip, 96.0));
    const auto snapshot = TimelineSnapshot::buildFrom(doc);
    ASSERT_EQ(snapshot->audioClips.size(), 1u);
    EXPECT_DOUBLE_EQ(snapshot->audioClips[0].sourceBpm, 96.0);
}

TEST(AudioClipWarpTest, ConsecutiveWarpedReadsContinueWithoutGaps) {
    synth::AudioClipStreamer streamer;
    ScopedTempDir root{"agentsynth_clip_warp_stream"};
    ASSERT_TRUE(writeTwoToneWav(root.dir.getChildFile(kClipAssetRef)));
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, 4.0, "c");
    ASSERT_TRUE(doc.setClipAsset(clip, kClipAssetRef, 0.0));
    ASSERT_TRUE(doc.setClipSourceBpm(clip, kLoopBpm));

    streamer.setPrefetchPausedForTest(true);
    streamer.setAssetRoots(root.dir, juce::File());
    streamer.setEngineSampleRate(kSampleRate);
    streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
    streamer.pumpForTest();
    const auto* handle = streamer.acquire(clip.value);
    ASSERT_NE(handle, nullptr);

    // 1.5 times faster, in blocks of 256 from the file's start: every block is served and the tone is steady.
    constexpr double kRatio = 1.5;
    constexpr int kBlock = 256;
    constexpr int kBlocks = 96;
    std::vector<float> left(kBlock * kBlocks), right(kBlock * kBlocks);
    for (int b = 0; b < kBlocks; ++b) {
        const double position = (double)b * kBlock * kRatio;
        EXPECT_EQ(streamer.readWarpedFrames(handle, position, kRatio, left.data() + b * kBlock,
                                            right.data() + b * kBlock, kBlock),
                  kBlock)
            << "block " << b;
        streamer.pumpForTest();
    }
    const int n = kBlock * kBlocks;
    EXPECT_NEAR(estimateHz(left.data(), n / 8, n - n / 8, kSampleRate), kLowHz, kLowHz * 0.01);
    // No dropout: every 256-frame block after the stretch's own onset carries the tone.
    for (int b = 2; b < kBlocks; ++b)
        EXPECT_GT(rms(left.data(), b * kBlock, (b + 1) * kBlock), 0.2) << "block " << b;
}

TEST(AudioClipWarpTest, ALocateIntoTheLoopPlaysFromThere) {
    synth::AudioClipStreamer streamer;
    ScopedTempDir root{"agentsynth_clip_warp_seek"};
    ASSERT_TRUE(writeTwoToneWav(root.dir.getChildFile(kClipAssetRef)));
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, 4.0, "c");
    ASSERT_TRUE(doc.setClipAsset(clip, kClipAssetRef, 0.0));
    ASSERT_TRUE(doc.setClipSourceBpm(clip, kLoopBpm));

    streamer.setPrefetchPausedForTest(true);
    streamer.setAssetRoots(root.dir, juce::File());
    streamer.setEngineSampleRate(kSampleRate);
    streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
    streamer.pumpForTest();
    const auto* handle = streamer.acquire(clip.value);
    ASSERT_NE(handle, nullptr);

    // A locate to the high half (1.2 s in): the stretch seeks there, so what plays is the high tone.
    constexpr int kBlock = 512;
    const double position = 1.2 * kSampleRate;
    std::vector<float> outL(kBlock * 16), outR(kBlock * 16);
    for (int b = 0; b < 16; ++b) {
        EXPECT_EQ(streamer.readWarpedFrames(handle, position + b * kBlock * 2.0, 2.0, outL.data() + b * kBlock,
                                            outR.data() + b * kBlock, kBlock),
                  kBlock);
        streamer.pumpForTest();
    }
    EXPECT_NEAR(estimateHz(outL.data(), kBlock * 2, kBlock * 14, kSampleRate), kHighHz, kHighHz * 0.01);
}

namespace {

const double kThreeSemitones = std::pow(2.0, 3.0 / 12.0);

std::function<void(TimelineDoc&, synth::ClipId)> shift(double semitones) {
    return [semitones](TimelineDoc& doc, synth::ClipId id) { doc.setClipPitchSemitones(id, semitones); };
}

/** The largest step between neighbouring samples in [begin, end): a click shows as one far above the tone's own. */
float largestStep(const float* data, int begin, int end) {
    float step = 0.0f;
    for (int i = begin + 1; i < end; ++i)
        step = std::max(step, std::abs(data[i] - data[i - 1]));
    return step;
}

} // namespace

TEST(ClipPitchAudioTest, ThreeSemitonesUpRaisesARecordingWithoutChangingItsLength) {
    const auto render = bounceLoopAt(kLoopBpm, 0.0, 4.0, shift(3.0));
    ASSERT_EQ(render.result, 1);
    ASSERT_TRUE(render.wav.ok);
    const float* data = render.wav.audio.getReadPointer(0);
    const double rate = render.wav.sampleRate;
    // Both halves stay where they were in time, each 3 semitones higher.
    EXPECT_NEAR(estimateHz(data, (int)(0.1 * rate), (int)(0.9 * rate), rate), kLowHz * kThreeSemitones, kLowHz * 0.01);
    EXPECT_NEAR(estimateHz(data, (int)(1.1 * rate), (int)(1.9 * rate), rate), kHighHz * kThreeSemitones,
                kHighHz * 0.01);
    EXPECT_GT(rms(data, (int)(0.01 * rate), (int)(0.1 * rate)), 0.2) << "sounds from the clip's start";
    EXPECT_NEAR(estimateHz(data, (int)(0.01 * rate), (int)(0.11 * rate), rate), kLowHz * kThreeSemitones, kLowHz * 0.03)
        << "already shifted in the first 100 ms of the export";
    EXPECT_GT(rms(data, (int)(1.9 * rate), (int)(1.98 * rate)), 0.2) << "and to its end";
    EXPECT_LT(rms(data, (int)(2.05 * rate), (int)(2.4 * rate)), 1.0e-3) << "but no further";
}

TEST(ClipPitchAudioTest, ALoopThatFollowsTheTempoIsShiftedAndStillFillsItsBeats) {
    const auto render = bounceLoopAt(240.0, kLoopBpm, 4.0, shift(-5.0));
    ASSERT_EQ(render.result, 1);
    ASSERT_TRUE(render.wav.ok);
    const float* data = render.wav.audio.getReadPointer(0);
    const double rate = render.wav.sampleRate;
    const double down = std::pow(2.0, -5.0 / 12.0);
    EXPECT_NEAR(estimateHz(data, (int)(0.1 * rate), (int)(0.4 * rate), rate), kLowHz * down, kLowHz * 0.015);
    EXPECT_NEAR(estimateHz(data, (int)(0.6 * rate), (int)(0.9 * rate), rate), kHighHz * down, kHighHz * 0.015);
    EXPECT_LT(rms(data, (int)(1.05 * rate), (int)(1.4 * rate)), 1.0e-3);
}

TEST(ClipPitchAudioTest, BackAtZeroTheRenderIsSampleForSampleTheOneBeforeAnyShift) {
    const auto shiftedAndBack = [](TimelineDoc& doc, synth::ClipId id) {
        doc.setClipPitchSemitones(id, 3.0);
        doc.setClipPitchSemitones(id, 0.0);
    };
    for (const double clipBpm : {0.0, kLoopBpm}) {
        const auto before = bounceLoopAt(240.0, clipBpm);
        const auto after = bounceLoopAt(240.0, clipBpm, 4.0, shiftedAndBack);
        ASSERT_EQ(before.result, 1);
        ASSERT_EQ(after.result, 1);
        ASSERT_EQ(before.wav.audio.getNumSamples(), after.wav.audio.getNumSamples());
        int different = 0;
        for (int i = 0; i < before.wav.audio.getNumSamples(); ++i)
            different += before.wav.audio.getSample(0, i) != after.wav.audio.getSample(0, i) ? 1 : 0;
        EXPECT_EQ(different, 0) << "clip tempo " << clipBpm;
    }
}

TEST(ClipPitchAudioTest, BothHalvesOfASplitClipPlayShiftedWithARampNotAClickAtTheCut) {
    const auto split = [](TimelineDoc& doc, synth::ClipId id) {
        doc.setClipPitchSemitones(id, 3.0);
        doc.splitClipAtTempo(id, 1.0, 0.5);
    };
    const auto render = bounceLoopAt(kLoopBpm, 0.0, 4.0, split);
    ASSERT_EQ(render.result, 1);
    ASSERT_TRUE(render.wav.ok);
    const float* data = render.wav.audio.getReadPointer(0);
    const double rate = render.wav.sampleRate;
    const int cut = (int)(0.5 * rate); // one beat in, inside the low tone
    EXPECT_NEAR(estimateHz(data, (int)(0.6 * rate), (int)(0.9 * rate), rate), kLowHz * kThreeSemitones, kLowHz * 0.01);
    // Each half fades over the 4 ms edge ramp (192 samples); the sound is whole right up to those ramps.
    for (int at = cut - 960; at < cut + 960; at += 240)
        if (at + 240 <= cut - 192 || at >= cut + 192) {
            EXPECT_GT(rms(data, at, at + 240), 0.2) << "5 ms window at sample " << at;
        }
    // A sine of this amplitude moves at most 2*pi*f*a/rate per sample; twice that is a step, not the tone.
    const double toneStep = 2.0 * juce::MathConstants<double>::pi * kLowHz * kThreeSemitones * kAmplitude / rate;
    EXPECT_LT(largestStep(data, cut - 960, cut + 960), 2.0 * toneStep);
}

TEST(ClipPitchAudioTest, ShiftingAPlayingClipSoundsAgainAfterOnePrefetchPassAndSurvivesALoopWrap) {
    synth::AudioClipStreamer streamer;
    ScopedTempDir root{"agentsynth_clip_pitch_stream"};
    ASSERT_TRUE(writeTwoToneWav(root.dir.getChildFile(kClipAssetRef)));
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, 4.0, "c");
    ASSERT_TRUE(doc.setClipAsset(clip, kClipAssetRef, 0.0));

    streamer.setPrefetchPausedForTest(true);
    streamer.setAssetRoots(root.dir, juce::File());
    streamer.setEngineSampleRate(kSampleRate);
    streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
    streamer.pumpForTest();
    const auto* handle = streamer.acquire(clip.value);
    ASSERT_NE(handle, nullptr);

    ASSERT_TRUE(doc.setClipPitchSemitones(clip, 3.0));
    streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
    streamer.pumpForTest();

    constexpr int kBlock = 512;
    constexpr int kBlocks = 32;
    std::vector<float> left(kBlock * kBlocks), right(kBlock * kBlocks);
    const auto play = [&] {
        for (int b = 0; b < kBlocks; ++b) {
            EXPECT_EQ(streamer.readWarpedFrames(handle, (double)b * kBlock, 1.0, left.data() + b * kBlock,
                                                right.data() + b * kBlock, kBlock, 3.0),
                      kBlock)
                << "block " << b;
            streamer.pumpForTest();
        }
        EXPECT_NEAR(estimateHz(left.data(), kBlock * 4, kBlock * 28, kSampleRate), kLowHz * kThreeSemitones,
                    kLowHz * 0.01);
    };
    play();
    play(); // the second pass starts back at 0: the jump a loop wrap makes
}

// Pitch changed while the song plays (0 -> +3 -> +4 -> 0), read block by block as the track's module does, against the
// same plain/stretched switch a tempo change through the clip's own tempo already makes.
TEST(ClipPitchAudioTest, ChangingThePitchWhilePlayingLeavesNoGap) {
    synth::AudioClipStreamer streamer;
    ScopedTempDir root{"agentsynth_clip_pitch_live"};
    ASSERT_TRUE(writeTwoToneWav(root.dir.getChildFile(kClipAssetRef)));
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, 4.0, "c");
    ASSERT_TRUE(doc.setClipAsset(clip, kClipAssetRef, 0.0));
    streamer.setPrefetchPausedForTest(true);
    streamer.setAssetRoots(root.dir, juce::File());
    streamer.setEngineSampleRate(kSampleRate);
    streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
    streamer.pumpForTest();
    const auto* handle = streamer.acquire(clip.value);
    ASSERT_NE(handle, nullptr);

    constexpr int kBlock = 512;
    constexpr int kPerStep = 20;
    std::vector<float> left(kBlock * kPerStep * 4), right(left.size());
    const double steps[] = {0.0, 3.0, 4.0, 0.0};
    for (int b = 0; b < kPerStep * 4; ++b) {
        const double pitch = steps[b / kPerStep];
        const bool changed = b > 0 && b % kPerStep == 0;
        if (changed) {
            ASSERT_TRUE(doc.setClipPitchSemitones(clip, pitch));
            streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
        }
        float* l = left.data() + b * kBlock;
        float* r = right.data() + b * kBlock;
        if (pitch != 0.0) {
            streamer.readWarpedFrames(handle, (double)b * kBlock, 1.0, l, r, kBlock, pitch);
        } else {
            streamer.readFrames(handle, b * kBlock, l, r, kBlock);
            streamer.fadeOutOfWarp(handle, b * kBlock, l, r, kBlock);
        }
        streamer.pumpForTest(); // after the block: the prefetch thread is one block behind the change
    }
    for (int b = 0; b < kPerStep * 4; ++b)
        // A stretched tone's level dips for a moment after its shift changes (0.18 against 0.35 RMS); never silence.
        EXPECT_GT(rms(left.data(), b * kBlock, (b + 1) * kBlock), 0.1) << "silent block " << b;
    const double toneStep = 2.0 * juce::MathConstants<double>::pi * kLowHz * 1.3 * kAmplitude / kSampleRate;
    for (int step = 1; step < 4; ++step) {
        const int at = step * kPerStep * kBlock;
        const double largest = largestStep(left.data(), at - kBlock, at + 2 * kBlock);
        EXPECT_LT(largest, 2.0 * toneStep) << "switch " << step;
    }
}

// Pitch 0 on a clip that keeps its own speed is the plain read: every sample the streamer hands out is the file's,
// before any shift and again once a live shift back to 0 has faded out.
TEST(ClipPitchAudioTest, AtZeroThePlayedSamplesAreTheFilesOwnEvenAfterALiveShift) {
    synth::AudioClipStreamer streamer;
    ScopedTempDir root{"agentsynth_clip_pitch_exact"};
    ASSERT_TRUE(writeTwoToneWav(root.dir.getChildFile(kClipAssetRef)));
    const auto file = readWav(root.dir.getChildFile(kClipAssetRef));
    ASSERT_TRUE(file.ok);
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, 4.0, "c");
    ASSERT_TRUE(doc.setClipAsset(clip, kClipAssetRef, 0.0));
    streamer.setPrefetchPausedForTest(true);
    streamer.setAssetRoots(root.dir, juce::File());
    streamer.setEngineSampleRate(file.sampleRate);
    streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
    streamer.pumpForTest();
    const auto* handle = streamer.acquire(clip.value);
    ASSERT_NE(handle, nullptr);

    constexpr int kBlock = 512;
    constexpr int kPerStep = 8;
    std::vector<float> left(kBlock), right(kBlock);
    int different = 0;
    int compared = 0;
    for (int b = 0; b < kPerStep * 3; ++b) {
        const double pitch = b / kPerStep == 1 ? 3.0 : 0.0; // as recorded, shifted while playing, back to 0
        if (b > 0 && b % kPerStep == 0) {
            ASSERT_TRUE(doc.setClipPitchSemitones(clip, pitch));
            streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
        }
        if (pitch != 0.0) {
            streamer.readWarpedFrames(handle, (double)b * kBlock, 1.0, left.data(), right.data(), kBlock, pitch);
        } else {
            streamer.readFrames(handle, b * kBlock, left.data(), right.data(), kBlock);
            streamer.fadeOutOfWarp(handle, b * kBlock, left.data(), right.data(), kBlock);
            const bool fading = b == kPerStep * 2; // the one block that carries the cross-fade
            for (int i = fading ? synth::ClipWarp::kFadeFrames : 0; i < kBlock; ++i, ++compared)
                different += left[(std::size_t)i] != file.audio.getSample(0, b * kBlock + i) ? 1 : 0;
        }
        streamer.pumpForTest();
    }
    EXPECT_GT(compared, 7000);
    EXPECT_EQ(different, 0);
}

// The slot keeps one stretch for every clip and value it serves: a shift must not stay behind on a later unshifted
// read.
TEST(ClipPitchAudioTest, TheStretchForgetsAShiftWhenTheSameSlotGoesOnToFollowTheTempoAtZero) {
    synth::AudioClipStreamer streamer;
    ScopedTempDir root{"agentsynth_clip_pitch_reset"};
    ASSERT_TRUE(writeTwoToneWav(root.dir.getChildFile(kClipAssetRef)));
    TimelineDoc doc;
    const auto track = doc.addTrack(TrackKind::Audio, "A");
    const auto clip = doc.addClip(track, 0.0, 4.0, "c");
    ASSERT_TRUE(doc.setClipAsset(clip, kClipAssetRef, 0.0));
    ASSERT_TRUE(doc.setClipPitchSemitones(clip, 3.0));
    streamer.setPrefetchPausedForTest(true);
    streamer.setAssetRoots(root.dir, juce::File());
    streamer.setEngineSampleRate(kSampleRate);
    streamer.syncToSnapshot(*TimelineSnapshot::buildFrom(doc));
    streamer.pumpForTest();
    const auto* handle = streamer.acquire(clip.value);
    ASSERT_NE(handle, nullptr);

    constexpr int kBlock = 512;
    constexpr int kBlocks = 32;
    std::vector<float> left(kBlock * kBlocks), right(kBlock * kBlocks);
    const auto play = [&](double ratio, double pitch) {
        for (int b = 0; b < kBlocks; ++b) {
            streamer.readWarpedFrames(handle, (double)b * kBlock * ratio, ratio, left.data() + b * kBlock,
                                      right.data() + b * kBlock, kBlock, pitch);
            streamer.pumpForTest();
        }
        return estimateHz(left.data(), kBlock * 4, kBlock * 28, kSampleRate);
    };
    EXPECT_NEAR(play(1.0, 3.0), kLowHz * kThreeSemitones, kLowHz * 0.01);
    EXPECT_NEAR(play(1.25, 0.0), kLowHz, kLowHz * 0.01);
}
