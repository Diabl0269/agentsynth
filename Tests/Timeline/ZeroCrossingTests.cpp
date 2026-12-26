// ZeroCrossingTests.cpp -- the search for where audio crosses zero, which a selection dragged with snap off lands on.

#include "Timeline/ZeroCrossing.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

constexpr int kPeriod = 100; // sign changes at every multiple of 50

juce::AudioBuffer<float> sine(int channels, int numSamples) {
    juce::AudioBuffer<float> out(channels, numSamples);
    for (int channel = 0; channel < channels; ++channel)
        for (int i = 0; i < numSamples; ++i)
            out.setSample(channel, i,
                          (float)std::sin(juce::MathConstants<double>::twoPi * (i + 0.5) / (double)kPeriod));
    return out;
}

int find(const juce::AudioBuffer<float>& samples, int target, int radius = 40) {
    return synth::nearestZeroCrossing(samples, target, radius, 0, samples.getNumSamples() - 1).value_or(-1);
}

} // namespace

TEST(ZeroCrossing, ASineCrossesAtTheNearestSignChange) {
    const auto wave = sine(1, 400);
    EXPECT_EQ(find(wave, 110), 100);
    EXPECT_EQ(find(wave, 140), 150);
    EXPECT_EQ(find(wave, 200), 200) << "already on one";
    EXPECT_EQ(find(wave, 125), 100) << "of two equally near, the earlier";
}

TEST(ZeroCrossing, ACrossingAtTheWindowsEdgeCountsAndOneBeyondItDoesNot) {
    const auto wave = sine(1, 400);
    EXPECT_EQ(find(wave, 120, 20), 100);
    EXPECT_EQ(find(wave, 120, 19), -1);
}

TEST(ZeroCrossing, NothingOutsideTheGivenBoundsIsReturned) {
    const auto wave = sine(1, 400);
    EXPECT_EQ(synth::nearestZeroCrossing(wave, 110, 40, 101, 399).value_or(-1), 150);
    EXPECT_EQ(synth::nearestZeroCrossing(wave, 110, 40, 101, 149).value_or(-1), -1);
}

TEST(ZeroCrossing, AStereoFileIsJudgedByTheSumOfItsChannels) {
    EXPECT_EQ(find(sine(2, 400), 110), 100);
    auto opposed = sine(2, 400);
    opposed.applyGain(1, 0, 400, -1.0f);
    EXPECT_EQ(find(opposed, 110), 110) << "left and right cancel: the pointer's place is kept";
    auto leftOnly = sine(2, 400);
    leftOnly.clear(1, 0, 400);
    EXPECT_EQ(find(leftOnly, 110), 100);
}

TEST(ZeroCrossing, SilenceKeepsThePointersPlace) {
    juce::AudioBuffer<float> silence(2, 400);
    silence.clear();
    EXPECT_EQ(find(silence, 137), 137);
}

TEST(ZeroCrossing, ReversedAudioCrossesAtTheMirroredPlaces) {
    auto wave = sine(1, 400);
    wave.clear(0, 0, 40);
    for (int i = 0; i < 40; ++i)
        wave.setSample(0, i, 1.0f); // no crossing early on, so the two ends differ
    wave.reverse(0, 0, 400);
    EXPECT_EQ(find(wave, 390, 40), 350);
    EXPECT_EQ(find(wave, 390, 39), -1);
    EXPECT_EQ(find(wave, 290, 40), 300);
}
