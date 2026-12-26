// The pre-roll planner behind Render to audio and Freeze (docs/timeline/render-to-audio.md#what-is-rendered): how much
// music is played unwritten before the first written block, and where it ends.

#include "Transport/RenderPreRoll.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;

synth::TempoMapData constantTempo(double bpm = 120.0) { return synth::TempoMapData(bpm, 4, 4); }

synth::RenderPreRollInput range(double start, double end) {
    synth::RenderPreRollInput in;
    in.startBeat = start;
    in.endBeat = end;
    in.sampleRate = kRate;
    in.blockSize = kBlock;
    return in;
}

std::int64_t samplesAt(const synth::TempoMapData& tempo, double beat) {
    return (std::int64_t)std::llround(tempo.secondsFromBeat(beat) * kRate);
}

// The pre-roll ends exactly on the wrap and is a whole number of blocks, in the samples the transport counts.
void expectAligned(const synth::TempoMapData& tempo, const synth::RenderPreRollPlan& plan) {
    ASSERT_TRUE(plan.active);
    EXPECT_EQ(samplesAt(tempo, plan.wrapBeat) - samplesAt(tempo, plan.startBeat), (std::int64_t)plan.blocks * kBlock);
}

} // namespace

TEST(RenderPreRollTest, ALoopedRangePreRollsTheLoopsEndAndWrapsIntoTheRange) {
    const auto tempo = constantTempo();
    auto in = range(0.0, 8.0);
    in.looping = true;
    in.loopStartBeat = 0.0;
    in.loopEndBeat = 8.0;
    const auto plan = synth::planRenderPreRoll(tempo, in);
    ASSERT_TRUE(plan.active);
    EXPECT_TRUE(plan.loopWrap);
    EXPECT_EQ(plan.wrapBeat, 8.0);
    EXPECT_EQ(plan.blocks, 344) << "the whole 4 s loop, rounded down to blocks";
    EXPECT_GT(plan.startBeat, 0.0);
    EXPECT_LT(plan.startBeat, 0.1);
    expectAligned(tempo, plan);
}

TEST(RenderPreRollTest, ALoopedRangeThatEndsInsideTheLoopStillWrapsAtTheLoopEnd) {
    const auto tempo = constantTempo();
    auto in = range(0.0, 4.0);
    in.looping = true;
    in.loopStartBeat = 0.0;
    in.loopEndBeat = 8.0;
    const auto plan = synth::planRenderPreRoll(tempo, in);
    EXPECT_TRUE(plan.loopWrap);
    EXPECT_EQ(plan.wrapBeat, 8.0);
    expectAligned(tempo, plan);
}

TEST(RenderPreRollTest, ALongLoopIsCappedAtEightSeconds) {
    const auto tempo = constantTempo();
    auto in = range(0.0, 8.0);
    in.looping = true;
    in.loopStartBeat = 0.0;
    in.loopEndBeat = 32.0; // 16 s
    const auto plan = synth::planRenderPreRoll(tempo, in);
    EXPECT_TRUE(plan.loopWrap);
    EXPECT_EQ(plan.blocks, (int)std::floor(8.0 * kRate / kBlock));
    EXPECT_NEAR(plan.startBeat, 32.0 - 16.0, 0.05);
    expectAligned(tempo, plan);
}

TEST(RenderPreRollTest, ARangeBeforeWhichThereIsMusicPreRollsThePrecedingBars) {
    const auto tempo = constantTempo();
    const auto plan = synth::planRenderPreRoll(tempo, range(8.0, 12.0));
    ASSERT_TRUE(plan.active);
    EXPECT_FALSE(plan.loopWrap);
    EXPECT_EQ(plan.wrapBeat, 8.0);
    EXPECT_EQ(plan.blocks, 344);
    expectAligned(tempo, plan);
}

TEST(RenderPreRollTest, ALongStretchBeforeTheRangeIsCappedAtEightSeconds) {
    const auto tempo = constantTempo();
    const auto plan = synth::planRenderPreRoll(tempo, range(40.0, 44.0)); // 20 s in
    EXPECT_EQ(plan.blocks, (int)std::floor(8.0 * kRate / kBlock));
    EXPECT_NEAR(plan.startBeat, 40.0 - 16.0, 0.05);
    expectAligned(tempo, plan);
}

TEST(RenderPreRollTest, ARangeNearTheStartOfTheSongPreRollsOnlyWhatIsThere) {
    const auto tempo = constantTempo();
    const auto plan = synth::planRenderPreRoll(tempo, range(0.5, 2.0)); // 0.25 s = 11025 samples
    ASSERT_TRUE(plan.active);
    EXPECT_EQ(plan.blocks, 21);
    EXPECT_GE(plan.startBeat, 0.0) << "never before beat 0";
    expectAligned(tempo, plan);
}

TEST(RenderPreRollTest, ARangeFromBeatZeroOutsideALoopHasNoPreRoll) {
    EXPECT_FALSE(synth::planRenderPreRoll(constantTempo(), range(0.0, 8.0)).active);
}

TEST(RenderPreRollTest, LessThanOneBlockOfMusicBeforeTheRangeIsNoPreRoll) {
    // 0.002 beat is 0.001 s, 44 samples.
    EXPECT_FALSE(synth::planRenderPreRoll(constantTempo(), range(0.002, 2.0)).active);
}

TEST(RenderPreRollTest, ALoopThatTheRangeDoesNotStartOnIsTreatedAsPrecedingBars) {
    auto in = range(4.0, 8.0);
    in.looping = true;
    in.loopStartBeat = 0.0;
    in.loopEndBeat = 8.0;
    const auto plan = synth::planRenderPreRoll(constantTempo(), in);
    ASSERT_TRUE(plan.active);
    EXPECT_FALSE(plan.loopWrap);
    EXPECT_EQ(plan.wrapBeat, 4.0);
}

TEST(RenderPreRollTest, ARangeLongerThanTheLoopIsTreatedAsPrecedingBars) {
    auto in = range(0.0, 12.0);
    in.looping = true;
    in.loopStartBeat = 0.0;
    in.loopEndBeat = 8.0;
    EXPECT_FALSE(synth::planRenderPreRoll(constantTempo(), in).active) << "from beat 0 there is nothing before it";
}

TEST(RenderPreRollTest, ALoopThatIsOffPlansAsPrecedingBars) {
    auto in = range(8.0, 16.0);
    in.looping = false;
    in.loopStartBeat = 8.0;
    in.loopEndBeat = 16.0;
    const auto plan = synth::planRenderPreRoll(constantTempo(), in);
    ASSERT_TRUE(plan.active);
    EXPECT_FALSE(plan.loopWrap);
}

TEST(RenderPreRollTest, AlignmentHoldsAcrossATempoChange) {
    synth::TempoChangeList changes;
    changes.items[0].bar = 2;
    changes.items[0].bpm = 90.0;
    changes.count = 1;
    const synth::TempoMapData tempo(120.0, 4, 4, changes);
    const auto preceding = synth::planRenderPreRoll(tempo, range(16.0, 20.0));
    expectAligned(tempo, preceding);
    auto in = range(0.0, 16.0);
    in.looping = true;
    in.loopStartBeat = 0.0;
    in.loopEndBeat = 16.0;
    const auto looped = synth::planRenderPreRoll(tempo, in);
    EXPECT_TRUE(looped.loopWrap);
    expectAligned(tempo, looped);
}

TEST(RenderPreRollTest, EveryBlockSizeAndRateAlignsExactly) {
    for (const double rate : {44100.0, 48000.0, 96000.0})
        for (const int block : {64, 256, 512, 1024}) {
            auto in = range(8.0, 12.0);
            in.sampleRate = rate;
            in.blockSize = block;
            const auto tempo = constantTempo(133.0);
            const auto plan = synth::planRenderPreRoll(tempo, in);
            ASSERT_TRUE(plan.active);
            const auto wrap = (std::int64_t)std::llround(tempo.secondsFromBeat(plan.wrapBeat) * rate);
            const auto start = (std::int64_t)std::llround(tempo.secondsFromBeat(plan.startBeat) * rate);
            EXPECT_EQ(wrap - start, (std::int64_t)plan.blocks * block) << rate << " " << block;
        }
}

// A pre-roll is bounded whatever the beats and the cap are: no overflowed sample count may become a huge block count.
TEST(RenderPreRollTest, AHugeCapOrAHugeBeatNeverPlansMoreThanTheHardBlockLimit) {
    const auto tempo = constantTempo();
    auto longCap = range(4000.0, 4008.0);
    longCap.maxSeconds = 1.0e15;
    const auto capped = synth::planRenderPreRoll(tempo, longCap);
    EXPECT_LE(capped.blocks, synth::kMaxPreRollBlocks);

    auto farAway = range(1.0e15, 1.0e15 + 8.0);
    const auto far = synth::planRenderPreRoll(tempo, farAway);
    EXPECT_FALSE(far.active);
    EXPECT_EQ(far.blocks, 0);

    auto notANumber = range(8.0, 16.0);
    notANumber.maxSeconds = std::nan("");
    EXPECT_FALSE(synth::planRenderPreRoll(tempo, notANumber).active);
}
