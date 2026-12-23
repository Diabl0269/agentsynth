// A Stereo strip's pan mode (docs/mixer/mixer.md#stereo-pan-mode). Balance, the default, turns the other leg down only.
// Whole moves the whole stereo sound: hard left plays both input legs on the left, hard right mirrors it sample for
// sample, and centre is bit for bit what Balance gives. A Mono strip ignores the mode. The mode is trusted extra state
// ("panMode"), absent meaning Balance, and a change glides through the strip's smoothers instead of clicking.
//
// Kind: leg-asymmetry. A wide unison sound panned hard left played one leg's voices and hard right the other's, so
// the two sides sounded different (the left brighter); in Whole mode both sides play the same sum.

#include "Mixer/StereoPanMode.h"
#include "Modules/ChannelStripModule.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace stereo_pan_mode_tests {

constexpr double kRate = 48000.0;
constexpr int kBlock = 64;
constexpr int kR = ChannelStripModule::kRightBase;

void setPan(ChannelStripModule& strip, float pan) {
    for (auto* p : strip.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p); ranged && ranged->getParameterID() == "pan")
            ranged->setValueNotifyingHost(ranged->convertTo0to1(pan));
}

/** Different content on each leg and in each sample, so a leg that crossed over or a scale off by one shows. */
juce::AudioBuffer<float> legs(int block) {
    juce::AudioBuffer<float> buffer(ChannelStripModule::kNumOutputs, kBlock);
    buffer.clear();
    for (int i = 0; i < kBlock; ++i) {
        const int n = block * kBlock + i;
        buffer.setSample(0, i, 0.6f * std::sin(0.013f * (float)n));
        buffer.setSample(kR, i, 0.3f * std::sin(0.071f * (float)n + 1.0f));
    }
    return buffer;
}

/** Runs `blocks` blocks (enough for the 20 ms ramps to settle) and returns the last one's output. */
juce::AudioBuffer<float> settle(ChannelStripModule& strip, int blocks = 40) {
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> out;
    for (int b = 0; b < blocks; ++b) {
        out = legs(b);
        strip.processBlock(out, midi);
    }
    return out;
}

juce::AudioBuffer<float> lastInput(int blocks = 40) { return legs(blocks - 1); }

} // namespace stereo_pan_mode_tests

using namespace stereo_pan_mode_tests;

TEST(StereoPanMode, BalanceIsTheDefaultAndAbsentStateReadsAsBalance) {
    ChannelStripModule strip;
    EXPECT_EQ(strip.getStereoPanMode(), synth::StereoPanMode::Balance);
    strip.setStereoPanMode(synth::StereoPanMode::Whole);
    auto* state = new juce::DynamicObject();
    state->setProperty("shape", "stereo");
    strip.setExtraState(juce::var(state)); // saved before the mode existed: no "panMode"
    EXPECT_EQ(strip.getStereoPanMode(), synth::StereoPanMode::Balance);
}

TEST(StereoPanMode, ModeRoundTripsThroughExtraState) {
    ChannelStripModule a;
    a.setStereoPanMode(synth::StereoPanMode::Whole);
    const auto saved = a.getExtraState();
    EXPECT_EQ(saved.getProperty("panMode", {}).toString(), "whole");
    ChannelStripModule b;
    b.setExtraState(saved);
    EXPECT_EQ(b.getStereoPanMode(), synth::StereoPanMode::Whole);
}

TEST(StereoPanMode, CentreIsBitIdenticalToBalance) {
    ChannelStripModule whole, balance;
    whole.setStereoPanMode(synth::StereoPanMode::Whole);
    whole.prepareToPlay(kRate, kBlock);
    balance.prepareToPlay(kRate, kBlock);
    const auto a = settle(whole), b = settle(balance), in = lastInput();
    for (int i = 0; i < kBlock; ++i) {
        ASSERT_EQ(a.getSample(0, i), b.getSample(0, i)) << "left, sample " << i;
        ASSERT_EQ(a.getSample(kR, i), b.getSample(kR, i)) << "right, sample " << i;
        ASSERT_EQ(a.getSample(0, i), in.getSample(0, i)) << "centre passes the left leg through";
    }
}

TEST(StereoPanMode, HardLeftPlaysBothLegsOnTheLeft) {
    ChannelStripModule strip;
    strip.setStereoPanMode(synth::StereoPanMode::Whole);
    strip.prepareToPlay(kRate, kBlock);
    setPan(strip, -1.0f);
    const auto out = settle(strip), in = lastInput();
    for (int i = 0; i < kBlock; ++i) {
        ASSERT_FLOAT_EQ(out.getSample(0, i), in.getSample(0, i) + in.getSample(kR, i)) << "sample " << i;
        ASSERT_EQ(out.getSample(kR, i), 0.0f) << "the right side is empty at a hard left pan";
    }
}

// Guard: what a hard left pan plays on the left is exactly what a hard right pan plays on the right.
TEST(StereoPanMode, HardLeftMirrorsHardRightSampleForSample) {
    ChannelStripModule left, right;
    left.setStereoPanMode(synth::StereoPanMode::Whole);
    right.setStereoPanMode(synth::StereoPanMode::Whole);
    left.prepareToPlay(kRate, kBlock);
    right.prepareToPlay(kRate, kBlock);
    setPan(left, -1.0f);
    setPan(right, 1.0f);
    const auto l = settle(left), r = settle(right);
    for (int i = 0; i < kBlock; ++i) {
        ASSERT_EQ(l.getSample(0, i), r.getSample(kR, i)) << "sample " << i;
        ASSERT_EQ(l.getSample(kR, i), r.getSample(0, i)) << "both far sides silent, sample " << i;
    }
}

TEST(StereoPanMode, HalfLeftMovesTheRightLegToTheCentre) {
    ChannelStripModule strip;
    strip.setStereoPanMode(synth::StereoPanMode::Whole);
    strip.prepareToPlay(kRate, kBlock);
    setPan(strip, -0.5f);
    const auto out = settle(strip), in = lastInput();
    const float half = std::sqrt(0.5f);
    for (int i = 0; i < kBlock; ++i) {
        ASSERT_NEAR(out.getSample(0, i), in.getSample(0, i) + half * in.getSample(kR, i), 1.0e-6f);
        ASSERT_NEAR(out.getSample(kR, i), half * in.getSample(kR, i), 1.0e-6f);
    }
}

TEST(StereoPanMode, BalanceStillTurnsTheOtherLegDown) {
    ChannelStripModule strip;
    strip.setStereoPanMode(synth::StereoPanMode::Balance);
    strip.prepareToPlay(kRate, kBlock);
    setPan(strip, -1.0f);
    const auto out = settle(strip), in = lastInput();
    for (int i = 0; i < kBlock; ++i) {
        ASSERT_EQ(out.getSample(0, i), in.getSample(0, i));
        ASSERT_EQ(out.getSample(kR, i), 0.0f);
    }
}

TEST(StereoPanMode, AMonoStripIgnoresTheMode) {
    ChannelStripModule whole, balance;
    ASSERT_TRUE(whole.setShape(ChannelStripModule::Shape::Mono));
    ASSERT_TRUE(balance.setShape(ChannelStripModule::Shape::Mono));
    whole.setStereoPanMode(synth::StereoPanMode::Whole);
    whole.prepareToPlay(kRate, kBlock);
    balance.prepareToPlay(kRate, kBlock);
    setPan(whole, -0.5f);
    setPan(balance, -0.5f);
    const auto a = settle(whole), b = settle(balance);
    for (int i = 0; i < kBlock; ++i) {
        ASSERT_EQ(a.getSample(0, i), b.getSample(0, i));
        ASSERT_EQ(a.getSample(kR, i), b.getSample(kR, i));
    }
}

// Switching mode at a hard pan moves the right leg across over the ramp, never in one sample.
TEST(StereoPanMode, AModeChangeGlidesInsteadOfJumping) {
    ChannelStripModule strip;
    strip.setStereoPanMode(synth::StereoPanMode::Balance);
    strip.prepareToPlay(kRate, kBlock);
    setPan(strip, -1.0f);
    juce::MidiBuffer midi;
    juce::AudioBuffer<float> dc(ChannelStripModule::kNumOutputs, kBlock);
    const auto feed = [&] {
        dc.clear();
        for (int i = 0; i < kBlock; ++i) {
            dc.setSample(0, i, 0.0f);
            dc.setSample(kR, i, 0.5f); // only the right leg carries sound
        }
        strip.processBlock(dc, midi);
    };
    for (int b = 0; b < 40; ++b)
        feed();
    ASSERT_EQ(dc.getSample(0, kBlock - 1), 0.0f) << "Balance at hard left: the right leg's sound is gone";
    strip.setStereoPanMode(synth::StereoPanMode::Whole);
    float previous = 0.0f, biggestStep = 0.0f;
    for (int b = 0; b < 40; ++b) {
        feed();
        for (int i = 0; i < kBlock; ++i) {
            biggestStep = std::max(biggestStep, std::abs(dc.getSample(0, i) - previous));
            previous = dc.getSample(0, i);
        }
    }
    EXPECT_FLOAT_EQ(previous, 0.5f) << "Whole at hard left: the right leg plays on the left";
    EXPECT_LT(biggestStep, 0.01f) << "the change glides over the 20 ms ramp";
}

TEST(StereoPanMode, WholeMatrixEndsAreExact) {
    const auto centre = synth::wholeSoundPanMatrix(0.0f);
    EXPECT_EQ(centre.leftToLeft, 1.0f);
    EXPECT_EQ(centre.rightToLeft, 0.0f);
    EXPECT_EQ(centre.leftToRight, 0.0f);
    EXPECT_EQ(centre.rightToRight, 1.0f);
    const auto hardLeft = synth::wholeSoundPanMatrix(-1.0f), hardRight = synth::wholeSoundPanMatrix(1.0f);
    EXPECT_EQ(hardLeft.leftToLeft, hardRight.rightToRight);
    EXPECT_EQ(hardLeft.rightToLeft, hardRight.leftToRight);
    EXPECT_EQ(hardLeft.rightToLeft, 1.0f);
    EXPECT_EQ(hardLeft.leftToRight + hardLeft.rightToRight, 0.0f);
}
