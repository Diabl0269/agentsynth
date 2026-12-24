// LoudnessMeterTests.cpp (docs/mixer/loudness.md): synth::LoudnessMeter against ITU-R BS.1770-4 / EBU Tech 3341 --
// the published 48 kHz filter table, the 997 Hz calibration tone at three sample rates, both gates, and the rules
// process() keeps on the audio thread (any block size, no allocation, survives a bad sample).
#include "../Modules/Filter/AllocationCounter.h"
#include "Mixer/LoudnessMeter.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <juce_core/juce_core.h>
#include <vector>

using synth::LoudnessMeter;

namespace {

float gainOf(double db) { return (float)std::pow(10.0, db / 20.0); }

std::vector<float> sine(double sampleRate, double seconds, double peakDb, double hz = 997.0) {
    std::vector<float> out((size_t)std::llround(sampleRate * seconds));
    const double step = juce::MathConstants<double>::twoPi * hz / sampleRate;
    const double gain = gainOf(peakDb);
    for (size_t i = 0; i < out.size(); ++i)
        out[i] = (float)(gain * std::sin(step * (double)i));
    return out;
}

void feed(LoudnessMeter& meter, const std::vector<float>& left, const std::vector<float>* right, int blockSize = 512,
          bool count = true) {
    const int total = (int)left.size();
    for (int at = 0; at < total; at += blockSize)
        meter.process(left.data() + at, right != nullptr ? right->data() + at : nullptr,
                      std::min(blockSize, total - at), count);
}

/** A tone at `peakDb` in both channels, which reads `peakDb` LUFS. */
void feedTone(LoudnessMeter& meter, double seconds, double peakDb, bool count = true) {
    const auto tone = sine(meter.getSampleRate(), seconds, peakDb);
    feed(meter, tone, &tone, 512, count);
}

bool isSilent(float reading) { return reading == LoudnessMeter::kSilence; }

} // namespace

TEST(LoudnessMeterTest, TheFiltersDerivedAt48kAreThePublishedTable) {
    const auto filters = LoudnessMeter::kWeightingFor(48000.0);
    EXPECT_NEAR(filters[0].b0, 1.53512485958697, 1e-9);
    EXPECT_NEAR(filters[0].b1, -2.69169618940638, 1e-9);
    EXPECT_NEAR(filters[0].b2, 1.19839281085285, 1e-9);
    EXPECT_NEAR(filters[0].a1, -1.69065929318241, 1e-9);
    EXPECT_NEAR(filters[0].a2, 0.73248077421585, 1e-9);
    EXPECT_EQ(filters[1].b0, 1.0);
    EXPECT_EQ(filters[1].b1, -2.0);
    EXPECT_EQ(filters[1].b2, 1.0);
    EXPECT_NEAR(filters[1].a1, -1.99004745483398, 1e-9);
    EXPECT_NEAR(filters[1].a2, 0.99007225036621, 1e-9);
}

TEST(LoudnessMeterTest, AFullScale997HzToneReadsMinusThreeInOneChannelAndZeroInBothAtEveryRate) {
    for (const double rate : {44100.0, 48000.0, 96000.0}) {
        SCOPED_TRACE(rate);
        const auto tone = sine(rate, 5.0, 0.0);
        const std::vector<float> silence(tone.size(), 0.0f);
        for (const bool both : {false, true}) {
            LoudnessMeter meter;
            meter.prepare(rate);
            feed(meter, tone, both ? &tone : &silence);
            const float expected = both ? 0.0f : -3.01f;
            EXPECT_NEAR(meter.getMomentary(), expected, 0.1f);
            EXPECT_NEAR(meter.getShortTerm(), expected, 0.1f);
            EXPECT_NEAR(meter.getIntegrated(), expected, 0.1f);
        }
        LoudnessMeter mono;
        mono.prepare(rate);
        feed(mono, tone, nullptr);
        EXPECT_NEAR(mono.getIntegrated(), -3.01f, 0.1f) << "a mono signal is one channel";
    }
}

// EBU Tech 3341's gating case: the quiet tone sits more than 10 LU under the loud one, so it is left out.
TEST(LoudnessMeterTest, TheRelativeGateLeavesQuietPassagesOutOfTheIntegratedNumber) {
    LoudnessMeter meter;
    feedTone(meter, 10.0, -36.0);
    feedTone(meter, 60.0, -23.0);
    feedTone(meter, 10.0, -36.0);
    EXPECT_NEAR(meter.getIntegrated(), -23.0f, 0.1f);
}

TEST(LoudnessMeterTest, APassageInsideTheRelativeGateCounts) {
    LoudnessMeter meter;
    feedTone(meter, 20.0, -20.0);
    feedTone(meter, 20.0, -26.0);
    const double mean = 10.0 * std::log10((std::pow(10.0, -2.0) + std::pow(10.0, -2.6)) / 2.0);
    EXPECT_NEAR(meter.getIntegrated(), (float)mean, 0.1f);
}

TEST(LoudnessMeterTest, SignalUnderTheAbsoluteGateReadsSilentAndNeverCounts) {
    LoudnessMeter meter;
    EXPECT_TRUE(isSilent(meter.getMomentary()));
    EXPECT_TRUE(isSilent(meter.getShortTerm()));
    EXPECT_TRUE(isSilent(meter.getIntegrated()));

    feedTone(meter, 5.0, -75.0);
    EXPECT_TRUE(isSilent(meter.getMomentary()));
    EXPECT_TRUE(isSilent(meter.getShortTerm()));
    EXPECT_TRUE(isSilent(meter.getIntegrated()));

    // Sixty five seconds of near silence around a five second tone never count. The 400 ms blocks that straddle the
    // tone's two edges do, at a quarter, a half and three quarters of its power: 47 whole blocks and 6 halves on
    // average.
    feedTone(meter, 30.0, -75.0);
    feedTone(meter, 5.0, -20.0);
    feedTone(meter, 35.0, -75.0);
    EXPECT_NEAR(meter.getIntegrated(), -20.0f + 10.0f * std::log10(50.0f / 53.0f), 0.05f);
    EXPECT_TRUE(isSilent(meter.getShortTerm())) << "the windows have emptied";
}

TEST(LoudnessMeterTest, TheReadingsDoNotDependOnTheBlockSize) {
    auto left = sine(44100.0, 6.0, -12.0);
    const auto other = sine(44100.0, 6.0, -20.0, 220.0);
    for (size_t i = 0; i < left.size(); ++i)
        left[i] *= 0.5f + 0.5f * std::sin((float)i * 0.00007f);
    LoudnessMeter whole;
    whole.prepare(44100.0);
    whole.process(left.data(), other.data(), (int)left.size());
    ASSERT_FALSE(isSilent(whole.getIntegrated()));
    for (const int blockSize : {1, 37, 64, 512, 4410, 8192}) {
        SCOPED_TRACE(blockSize);
        LoudnessMeter meter;
        meter.prepare(44100.0);
        feed(meter, left, &other, blockSize);
        EXPECT_NEAR(meter.getMomentary(), whole.getMomentary(), 1e-3f);
        EXPECT_NEAR(meter.getShortTerm(), whole.getShortTerm(), 1e-3f);
        EXPECT_NEAR(meter.getIntegrated(), whole.getIntegrated(), 1e-3f);
    }
}

TEST(LoudnessMeterTest, ShortTermFollowsTheLastThreeSecondsAndMomentaryTheLast400Ms) {
    LoudnessMeter meter;
    feedTone(meter, 4.0, -20.0);
    feedTone(meter, 0.5, -10.0);
    EXPECT_NEAR(meter.getMomentary(), -10.0f, 0.1f);
    EXPECT_GT(meter.getShortTerm(), -20.0f);
    EXPECT_LT(meter.getShortTerm(), -12.0f);
    feedTone(meter, 3.0, -10.0);
    EXPECT_NEAR(meter.getShortTerm(), -10.0f, 0.1f);
}

TEST(LoudnessMeterTest, ResettingTheIntegratedNumberForgetsWhatCameBeforeAndLeavesTheWindowsRunning) {
    LoudnessMeter meter;
    feedTone(meter, 5.0, -10.0);
    meter.resetIntegrated();
    EXPECT_TRUE(isSilent(meter.getIntegrated()));
    EXPECT_NEAR(meter.getShortTerm(), -10.0f, 0.1f);
    feedTone(meter, 5.0, -30.0);
    EXPECT_NEAR(meter.getIntegrated(), -30.0f, 0.15f);

    meter.reset();
    EXPECT_TRUE(isSilent(meter.getMomentary()));
    EXPECT_TRUE(isSilent(meter.getShortTerm()));
    EXPECT_TRUE(isSilent(meter.getIntegrated()));
}

// Counting starts part-way through a 100 ms step: the first counted block must hold none of the loud sound before it.
TEST(LoudnessMeterTest, SoundFromBeforeCountingBeganNeverReachesTheIntegratedNumber) {
    LoudnessMeter meter;
    feedTone(meter, 2.05, -3.0, false);
    EXPECT_TRUE(isSilent(meter.getIntegrated()));
    EXPECT_NEAR(meter.getShortTerm(), -3.0f - 1.76f, 0.2f) << "2 of the window's 3 seconds have sound";
    const std::vector<float> settle(480, 0.0f); // 10 ms for the filters to let go of the loud tone
    feed(meter, settle, &settle, 480, false);
    feedTone(meter, 0.45, -30.0);
    EXPECT_NEAR(meter.getIntegrated(), -30.0f, 0.5f);
}

TEST(LoudnessMeterTest, ANewSampleRateRestartsTheWindowsAndKeepsTheIntegratedNumber) {
    LoudnessMeter meter;
    feedTone(meter, 5.0, -20.0);
    meter.prepare(96000.0);
    EXPECT_TRUE(isSilent(meter.getShortTerm()));
    EXPECT_NEAR(meter.getIntegrated(), -20.0f, 0.1f);
    feedTone(meter, 5.0, -20.0);
    EXPECT_NEAR(meter.getShortTerm(), -20.0f, 0.1f);
    EXPECT_NEAR(meter.getIntegrated(), -20.0f, 0.1f);
}

TEST(LoudnessMeterTest, ABadSampleIsDroppedAndTheMeterRecovers) {
    LoudnessMeter meter;
    std::vector<float> bad(512, 0.1f);
    bad[7] = std::numeric_limits<float>::quiet_NaN();
    bad[9] = std::numeric_limits<float>::infinity();
    feed(meter, bad, &bad);
    feedTone(meter, 4.0, -20.0);
    EXPECT_NEAR(meter.getMomentary(), -20.0f, 0.1f);
    EXPECT_NEAR(meter.getShortTerm(), -20.0f, 0.1f);
}

TEST(LoudnessMeterTest, ASignalFarPastFullScaleStillReads) {
    LoudnessMeter meter;
    feedTone(meter, 2.0, 24.0);
    EXPECT_NEAR(meter.getIntegrated(), 24.0f, 0.1f);
}

TEST(LoudnessMeterTest, ProcessingAndResettingNeverAllocate) {
    LoudnessMeter meter;
    const auto tone = sine(48000.0, 5.0, -10.0);
    const synth::test::AllocationScope scope;
    feed(meter, tone, &tone);
    meter.resetIntegrated();
    meter.prepare(44100.0);
    feed(meter, tone, nullptr);
    meter.reset();
    EXPECT_EQ(scope.count(), 0);
}
