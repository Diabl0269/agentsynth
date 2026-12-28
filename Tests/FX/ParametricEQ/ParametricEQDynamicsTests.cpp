// ParametricEQDynamicsTests.cpp (docs/modules/fx-modules.md#dynamic-bands): a band whose gain follows a level. The law
// and its four cases, the times it takes, that a band with Dynamic off is the plain EQ to the bit, and that nothing
// about it clicks, allocates or turns into NaN. What it listens to is ParametricEQKeyTests.cpp's.

#include "../../Modules/Filter/AllocationCounter.h"
#include "Modules/FX/ParametricEQ/ParametricEQDynamics.h"
#include "ParametricEQTestHelpers.h"
#include <chrono>
#include <iostream>
#include <limits>

using namespace eqtest;

namespace {

constexpr int kDynChannels = ParametricEQModule::kTotalInputChannels;

void setDynChoice(ParametricEQModule& eq, const juce::String& id, int index) {
    for (auto* p : eq.getParameters())
        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(p); choice != nullptr && choice->paramID == id) {
            choice->setValueNotifyingHost(choice->convertTo0to1((float)index));
            return;
        }
    FAIL() << "missing parameter " << id;
}

void setDynamic(ParametricEQModule& eq, int band, bool on) {
    boolParamById(eq, bandId(band, "Dyn"))->setValueNotifyingHost(on ? 1.0f : 0.0f);
}

struct DynSettings {
    float start = 0.0f, threshold = -24.0f, ratio = 3.0f, attack = 5.0f, release = 120.0f;
    bool below = false;
};

void setLaw(ParametricEQModule& eq, int band, const DynSettings& s) {
    setFloatParam(eq, bandId(band, "Start"), s.start);
    setFloatParam(eq, bandId(band, "Thresh"), s.threshold);
    setFloatParam(eq, bandId(band, "Ratio"), s.ratio);
    setFloatParam(eq, bandId(band, "Attack"), s.attack);
    setFloatParam(eq, bandId(band, "Release"), s.release);
    setDynChoice(eq, bandId(band, "When"), s.below ? 1 : 0);
}

using Signal = std::function<float(int sample)>;

Signal tone(float hz, float peakDb) {
    const float peak = juce::Decibels::decibelsToGain(peakDb);
    return [=](int i) {
        return peak * (float)std::sin(juce::MathConstants<double>::twoPi * (double)hz * i / kSampleRate);
    };
}

/** Feeds `signal` to both channels in blocks of `blockSize`, on from where the last call stopped. */
class Player {
public:
    explicit Player(ParametricEQModule& module, int maxBlock = kBlockSize)
        : eq(module) {
        eq.setPlayConfigDetails(kDynChannels, 2, kSampleRate, maxBlock);
        eq.prepareToPlay(kSampleRate, maxBlock);
    }
    std::vector<float> play(const Signal& signal, int numSamples, int blockSize = 64,
                            const std::function<void()>& eachBlock = {}) {
        std::vector<float> out;
        juce::MidiBuffer midi;
        for (int done = 0; done < numSamples;) {
            const int n = std::min(blockSize, numSamples - done);
            juce::AudioBuffer<float> buffer(kDynChannels, n);
            buffer.clear();
            for (int i = 0; i < n; ++i)
                for (int ch = 0; ch < 2; ++ch)
                    buffer.setSample(ch, i, signal(at + i));
            eq.processBlock(buffer, midi);
            out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + n);
            at += n;
            done += n;
            if (eachBlock)
                eachBlock();
        }
        return out;
    }

private:
    ParametricEQModule& eq;
    int at = 0;
};

float settledGain(const DynSettings& law, float gainDb, float levelDb, BandType type = BandType::Peak) {
    ParametricEQModule eq;
    enableShapedBand(eq, 1, type, 1000.0f, gainDb, 1.0f, 12);
    setLaw(eq, 1, law);
    setDynamic(eq, 1, true);
    Player(eq).play(tone(1000.0f, levelDb), (int)kSampleRate);
    return eq.getBandLiveState(1).gainNowDb;
}

/** The largest second difference: a step in a smooth signal stands far above the signal's own. */
float roughest(const std::vector<float>& x, size_t from = 2) {
    float worst = 0.0f;
    for (size_t i = std::max<size_t>(2, from); i < x.size(); ++i)
        worst = std::max(worst, std::abs(x[i] - 2.0f * x[i - 1] + x[i - 2]));
    return worst;
}

float rmsOf(const std::vector<float>& x, size_t from, size_t count) {
    double sum = 0.0;
    for (size_t i = from; i < from + count; ++i)
        sum += (double)x[i] * x[i];
    return (float)std::sqrt(sum / (double)count);
}

} // namespace

TEST(ParametricEQDynamics, TheAmountIsASoftKneeSixDbWideAndRatioOneNeverMoves) {
    using synth::eq::dynamicAmountDb;
    EXPECT_FLOAT_EQ(dynamicAmountDb(-3.0f, 4.0f), 0.0f);
    EXPECT_FLOAT_EQ(dynamicAmountDb(12.0f, 4.0f), 9.0f);
    EXPECT_FLOAT_EQ(dynamicAmountDb(3.0f, 2.0f), 1.5f) << "the knee meets the straight line";
    EXPECT_NEAR(dynamicAmountDb(0.0f, 2.0f), 0.375f, 1e-5f) << "half way through the knee";
    for (float over = -4.0f; over < 4.0f; over += 0.1f) {
        EXPECT_GE(dynamicAmountDb(over + 0.1f, 5.0f), dynamicAmountDb(over, 5.0f));
        EXPECT_FLOAT_EQ(dynamicAmountDb(over * 10.0f, 1.0f), 0.0f);
    }
}

TEST(ParametricEQDynamics, AboveAndBelowEachCutAndLift) {
    for (const float gain : {-12.0f, 12.0f}) {
        const float sign = gain < 0.0f ? -1.0f : 1.0f;
        const DynSettings above{0.0f, -30.0f, 2.0f};
        EXPECT_NEAR(settledGain(above, gain, -18.0f), sign * 6.0f, 0.1f) << "12 dB over at 2:1";
        EXPECT_NEAR(settledGain(above, gain, -45.0f), 0.0f, 0.01f) << "under the threshold it rests";
        EXPECT_NEAR(settledGain(above, gain, 0.0f), gain, 0.01f) << "never past the band's Gain";
        const DynSettings below{0.0f, -30.0f, 2.0f, 5.0f, 120.0f, true};
        EXPECT_NEAR(settledGain(below, gain, -42.0f), sign * 6.0f, 0.1f) << "12 dB under at 2:1";
        EXPECT_NEAR(settledGain(below, gain, -10.0f), 0.0f, 0.01f);
    }
}

TEST(ParametricEQDynamics, ItMovesFromStartTowardGainInEitherDirection) {
    EXPECT_NEAR(settledGain({6.0f, -30.0f, 2.0f}, -12.0f, -18.0f), 0.0f, 0.1f);
    EXPECT_NEAR(settledGain({-9.0f, -30.0f, 2.0f}, 3.0f, -18.0f), -3.0f, 0.1f);
    EXPECT_NEAR(settledGain({6.0f, -30.0f, 2.0f}, -12.0f, -60.0f), 6.0f, 0.01f) << "at rest it plays Start";
    EXPECT_NEAR(settledGain({6.0f, -80.0f, 1.0f}, -12.0f, 0.0f), 6.0f, 0.01f) << "ratio 1 never moves";
}

TEST(ParametricEQDynamics, TheGainItReadsIsTheGainYouHear) {
    ParametricEQModule eq;
    enableBand(eq, 1, 1000.0f, -12.0f, 1.0f);
    setLaw(eq, 1, {0.0f, -30.0f, 2.0f});
    setDynamic(eq, 1, true);
    const auto out = Player(eq).play(tone(1000.0f, -18.0f), (int)kSampleRate);
    const float heard = juce::Decibels::gainToDecibels(rmsOf(out, out.size() - 9600, 9600) * std::sqrt(2.0f)) + 18.0f;
    EXPECT_NEAR(heard, eq.getBandLiveState(1).gainNowDb, 0.1f);
    EXPECT_NEAR(eq.getBandLiveState(1).levelDb, -18.0f, 0.1f) << "the level is on the threshold's scale";
}

// A steady tone gives a steady gain even at the fastest attack: the level must not follow the wave itself.
TEST(ParametricEQDynamics, ASteadyToneHoldsTheGainStillAtTheFastestAttack) {
    for (const float hz : {50.0f, 200.0f, 3000.0f}) {
        ParametricEQModule eq;
        enableBand(eq, 1, hz, -12.0f, 1.0f);
        setLaw(eq, 1, {0.0f, -40.0f, 3.0f, 0.1f, 10.0f, true});
        setDynamic(eq, 1, true);
        Player player(eq);
        const auto signal = tone(hz, -6.0f);
        player.play(signal, (int)kSampleRate);
        float deepest = 0.0f;
        player.play(signal, 9600, 16, [&] { deepest = std::min(deepest, eq.getBandLiveState(1).gainNowDb); });
        EXPECT_NEAR(deepest, 0.0f, 0.01f) << hz << " Hz, listening for quiet";

        setLaw(eq, 1, {0.0f, -12.0f, 2.0f, 0.1f, 10.0f, false});
        player.play(signal, (int)kSampleRate);
        float low = 0.0f, high = -100.0f;
        player.play(signal, 9600, 16, [&] {
            low = std::min(low, eq.getBandLiveState(1).gainNowDb);
            high = std::max(high, eq.getBandLiveState(1).gainNowDb);
        });
        EXPECT_LT(high - low, 0.3f) << hz << " Hz, listening for loud";
    }
}

TEST(ParametricEQDynamics, TheDipFollowsABurstAndComesBack) {
    ParametricEQModule eq;
    enableBand(eq, 1, 200.0f, -12.0f, 1.0f);
    setLaw(eq, 1, {0.0f, -30.0f, 10.0f, 5.0f, 100.0f});
    setDynamic(eq, 1, true);
    Player player(eq);
    player.play(tone(200.0f, -60.0f), 9600);
    EXPECT_NEAR(eq.getBandLiveState(1).gainNowDb, 0.0f, 0.01f);
    player.play(tone(200.0f, -6.0f), 9600);
    EXPECT_NEAR(eq.getBandLiveState(1).gainNowDb, -12.0f, 0.1f);
    player.play(tone(200.0f, -60.0f), 24000);
    EXPECT_NEAR(eq.getBandLiveState(1).gainNowDb, 0.0f, 0.1f);
}

// The Compressor's meaning of the numbers: 1 - e^(-2 pi) of the way there after the time set. Halfway is 0.11 of it.
TEST(ParametricEQDynamics, AttackAndReleaseTakeTheTimeSet) {
    for (const float ms : {20.0f, 100.0f}) {
        ParametricEQModule eq;
        enableBand(eq, 1, 5000.0f, -12.0f, 1.0f);
        setLaw(eq, 1, {0.0f, -40.0f, 20.0f, ms, ms});
        setDynamic(eq, 1, true);
        Player player(eq);
        player.play(tone(5000.0f, -90.0f), 9600);
        const auto timeToHalf = [&](float level, bool down) {
            int samples = 0, found = -1;
            player.play(tone(5000.0f, level), (int)kSampleRate, 16, [&] {
                samples += 16;
                const float now = eq.getBandLiveState(1).gainNowDb;
                if (found < 0 && (down ? now <= -6.0f : now >= -6.0f))
                    found = samples;
            });
            return 1000.0f * (float)found / (float)kSampleRate;
        };
        const float expected = ms * std::log(2.0f) / juce::MathConstants<float>::twoPi;
        EXPECT_NEAR(timeToHalf(-6.0f, true), expected, 1.0f + 0.15f * expected) << "attack " << ms;
        // The level holds for up to 15 ms so a low note keeps it still, then lets go.
        const float release = timeToHalf(-90.0f, false);
        EXPECT_GE(release, expected);
        EXPECT_LE(release, expected + 17.0f) << "release " << ms;
    }
}

TEST(ParametricEQDynamics, TheBlockSizeNeverChangesTheSound) {
    const auto render = [](int blockSize) {
        ParametricEQModule eq;
        enableBand(eq, 1, 300.0f, -12.0f, 1.0f);
        setLaw(eq, 1, {3.0f, -30.0f, 4.0f, 1.0f, 40.0f});
        setDynamic(eq, 1, true);
        return Player(eq).play([](int i) { return (i / 3000) % 2 == 0 ? tone(300.0f, -6.0f)(i) : 0.0f; }, 24000,
                               blockSize);
    };
    const auto whole = render(512);
    // Within -90 dB, not to the bit: on Intel, juce::dsp::IIR::Filter zeroes a state below 1e-8 at each block's end.
    for (const int blockSize : {1, 7, 16, 37, 256}) {
        const auto split = render(blockSize);
        ASSERT_EQ(split.size(), whole.size());
        float furthest = 0.0f;
        for (size_t i = 0; i < whole.size(); ++i)
            furthest = std::max(furthest, std::abs(split[i] - whole[i]));
        EXPECT_LT(furthest, 3.0e-5f) << blockSize;
    }
}

// ---------- Dynamic off ----------

TEST(ParametricEQDynamics, DynamicOffIsThePlainBandToTheBitWhateverItsSettings) {
    for (const auto type :
         {BandType::Peak, BandType::LowShelf, BandType::HighShelf, BandType::Tilt, BandType::LowCut}) {
        const auto render = [&](bool touched) {
            ParametricEQModule eq;
            enableShapedBand(eq, 1, type, 400.0f, -9.0f, 1.3f, 24);
            if (touched) {
                setLaw(eq, 1, {7.0f, -60.0f, 20.0f, 0.1f, 10.0f, true});
                setDynChoice(eq, bandId(1, "Listen"), 3);
                setDynChoice(eq, bandId(1, "ListenRange"), 1);
                setFloatParam(eq, bandId(1, "KeyFreq"), 90.0f);
                setFloatParam(eq, bandId(1, "KeyQ"), 4.0f);
            }
            return Player(eq).play(tone(410.0f, -3.0f), 9600);
        };
        EXPECT_EQ(render(true), render(false));
    }
}

TEST(ParametricEQDynamics, SwitchingDynamicOffAndOnKeepsEverySetting) {
    ParametricEQModule eq;
    enableBand(eq, 1, 700.0f, -8.0f, 2.0f);
    setLaw(eq, 1, {4.0f, -33.0f, 7.0f, 12.0f, 340.0f, true});
    const auto values = [&] {
        std::vector<float> all;
        for (auto* p : eq.getParameters())
            all.push_back(p->getValue());
        return all;
    };
    const auto before = values();
    setDynamic(eq, 1, true);
    Player(eq).play(tone(700.0f, -6.0f), 9600);
    setDynamic(eq, 1, false);
    EXPECT_EQ(values(), before);
}

TEST(ParametricEQDynamics, OnACutANotchOrABandPassTheSettingsWaitAndDoNothing) {
    for (const auto type : {BandType::LowCut, BandType::HighCut, BandType::Notch, BandType::BandPass}) {
        const auto render = [&](bool dynamic) {
            ParametricEQModule eq;
            enableShapedBand(eq, 1, type, 400.0f, -9.0f, 1.3f, 24);
            setLaw(eq, 1, {0.0f, -80.0f, 20.0f});
            setDynamic(eq, 1, dynamic);
            EXPECT_FALSE(eq.canBandBeDynamic(1));
            EXPECT_FALSE(eq.isBandDynamic(1));
            const auto out = Player(eq).play(tone(410.0f, -3.0f), 9600);
            eq.setBandType(1, BandType::Peak);
            EXPECT_EQ(eq.isBandDynamic(1), dynamic) << "back on a bell the switch is where it was";
            return out;
        };
        EXPECT_EQ(render(true), render(false));
    }
}

TEST(ParametricEQDynamics, EveryTypeThatHasAGainMoves) {
    for (const auto type : {BandType::Peak, BandType::LowShelf, BandType::HighShelf, BandType::Tilt}) {
        ParametricEQModule eq;
        enableShapedBand(eq, 1, type, 1000.0f, -12.0f, 1.0f, 12);
        setLaw(eq, 1, {0.0f, -40.0f, 20.0f});
        setDynamic(eq, 1, true);
        EXPECT_TRUE(eq.isBandDynamic(1));
        Player(eq).play(tone(1000.0f, -6.0f), 24000);
        EXPECT_NEAR(eq.getBandLiveState(1).gainNowDb, -12.0f, 0.1f) << (int)type;
    }
}

// ---------- clicks, bad input, cost ----------

// A hard step of a 12 dB cut at this level would be 0.35 in one sample.
TEST(ParametricEQDynamics, AFastAttackTheSwitchAndATypeChangeNeverStepTheOutput) {
    const auto signal = tone(200.0f, -6.0f);
    const float smooth = 0.5f * std::pow(juce::MathConstants<float>::twoPi * 200.0f / (float)kSampleRate, 2.0f);
    struct Change {
        const char* name;
        std::function<void(ParametricEQModule&)> apply;
    };
    const std::vector<Change> changes = {
        {"threshold crossed", [](auto& eq) { setFloatParam(eq, bandId(1, "Thresh"), -40.0f); }},
        {"dynamic off", [](auto& eq) { setDynamic(eq, 1, false); }},
        {"start moved", [](auto& eq) { setFloatParam(eq, bandId(1, "Start"), 6.0f); }},
        {"to a shelf", [](auto& eq) { eq.setBandType(1, BandType::LowShelf); }},
        {"to a tilt", [](auto& eq) { eq.setBandType(1, BandType::Tilt); }},
        {"to a cut", [](auto& eq) { eq.setBandType(1, BandType::LowCut); }},
    };
    for (const auto& change : changes)
        for (const float threshold : {-40.0f, 0.0f}) {
            ParametricEQModule eq;
            enableBand(eq, 1, 200.0f, -12.0f, 1.0f);
            setLaw(eq, 1, {0.0f, threshold, 20.0f, 0.1f, 10.0f});
            setDynamic(eq, 1, true);
            Player player(eq);
            player.play(signal, 24000);
            change.apply(eq);
            const auto out = player.play(signal, 9600);
            EXPECT_LT(roughest(out), 0.02f) << change.name << " at " << threshold << ", the tone's own is " << smooth;
        }
}

TEST(ParametricEQDynamics, SwitchingDynamicOnWhileItPlaysNeverStepsTheOutput) {
    ParametricEQModule eq;
    enableBand(eq, 1, 200.0f, -12.0f, 1.0f);
    setLaw(eq, 1, {6.0f, 0.0f, 20.0f, 0.1f, 10.0f});
    Player player(eq);
    player.play(tone(200.0f, -6.0f), 24000);
    setDynamic(eq, 1, true);
    EXPECT_LT(roughest(player.play(tone(200.0f, -6.0f), 9600)), 0.02f);
    EXPECT_NEAR(eq.getBandLiveState(1).gainNowDb, 6.0f, 0.01f);
}

TEST(ParametricEQDynamics, SilenceAndBadSamplesLeaveNoNaNAndNoDenormals) {
    ParametricEQModule eq;
    for (int b = 0; b < kMaxBands; ++b) {
        enableBand(eq, b, ParametricEQModule::defaultFreqFor(b), 12.0f, 10.0f);
        setLaw(eq, b, {-12.0f, -80.0f, 20.0f, 0.1f, 10.0f, b % 2 == 0});
        setDynamic(eq, b, true);
    }
    Player player(eq);
    player.play(tone(300.0f, 0.0f), 4800);
    for (const float x : player.play([](int) { return 0.0f; }, (int)kSampleRate * 4)) {
        ASSERT_TRUE(std::isfinite(x));
        ASSERT_NE(std::fpclassify(x), FP_SUBNORMAL);
    }
    for (int b = 0; b < kMaxBands; ++b)
        EXPECT_TRUE(std::isfinite(eq.getBandLiveState(b).gainNowDb)) << b;
    // One bad sample must not leave the detector deaf: the gain is finite and moves again.
    player.play([](int) { return std::numeric_limits<float>::quiet_NaN(); }, 1);
    player.play(tone(300.0f, -6.0f), 9600);
    for (int b = 0; b < kMaxBands; ++b)
        EXPECT_TRUE(std::isfinite(eq.getBandLiveState(b).gainNowDb)) << b;
}

TEST(ParametricEQDynamics, BypassedOrMutedItListensToNothing) {
    ParametricEQModule eq;
    enableBand(eq, 1, 1000.0f, -12.0f, 1.0f);
    setLaw(eq, 1, {0.0f, -60.0f, 20.0f});
    setDynamic(eq, 1, true);
    Player player(eq);
    player.play(tone(1000.0f, -6.0f), 9600);
    EXPECT_LT(eq.getBandLiveState(1).gainNowDb, -11.0f);
    eq.setBypassed(true);
    player.play(tone(1000.0f, -6.0f), 9600);
    EXPECT_FLOAT_EQ(eq.getBandLiveState(1).levelDb, -100.0f);
}

TEST(ParametricEQDynamics, ReusingASlotStartsWithoutItsOldDynamics) {
    ParametricEQModule eq;
    enableBand(eq, 6, 1000.0f, -12.0f);
    setLaw(eq, 6, {5.0f, -60.0f, 20.0f, 1.0f, 900.0f, true});
    setDynamic(eq, 6, true);
    eq.setBandKey(6, 4);
    eq.copyBandDynamics(6, 7);
    EXPECT_TRUE(eq.isBandDynamic(7));
    EXPECT_EQ(eq.getBandKey(7), 4);
    eq.resetBandDynamics(6);
    for (const char* suffix :
         {"Dyn", "Start", "Thresh", "Ratio", "Attack", "Release", "When", "Listen", "ListenRange", "KeyFreq", "KeyQ"})
        for (auto* p : eq.getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p);
                ranged != nullptr && ranged->paramID == bandId(6, suffix)) {
                EXPECT_FLOAT_EQ(ranged->getValue(), ranged->getDefaultValue()) << suffix;
            }
}

TEST(ParametricEQDynamics, ProcessBlockNeverAllocatesWithEveryBandDynamic) {
    ParametricEQModule eq;
    for (int b = 0; b < kMaxBands; ++b) {
        enableBand(eq, b, ParametricEQModule::defaultFreqFor(b), -12.0f, 1.0f);
        setLaw(eq, b, {0.0f, -40.0f, 4.0f});
        setDynamic(eq, b, true);
        eq.setBandKey(b, b % 9 - 1);
    }
    eq.setSidechainKeyMask(0x0f);
    eq.setPlayConfigDetails(kDynChannels, 2, kSampleRate, kBlockSize);
    eq.prepareToPlay(kSampleRate, kBlockSize);
    juce::AudioBuffer<float> buffer(kDynChannels, kBlockSize);
    juce::MidiBuffer midi;
    synth::test::AllocationScope scope;
    for (int block = 0; block < 60; ++block) {
        eq.setBandType(6, block % 2 == 0 ? BandType::LowCut : BandType::Tilt);
        eq.setKeyListenBand(block % 3 == 0 ? 2 : -1);
        eq.setSidechainKeyMask(block % 2 == 0 ? 0x0fu : 0xf0u);
        for (int ch = 0; ch < kDynChannels; ++ch)
            for (int i = 0; i < kBlockSize; ++i)
                buffer.setSample(ch, i, (float)((i * 7 + ch) % 101) / 101.0f - 0.5f);
        eq.processBlock(buffer, midi);
    }
    EXPECT_EQ(scope.count(), 0);
}

// Beside ParametricEQPerformance's 24 x 96 dB/oct figure: 24 dynamic bells. Recorded, not asserted.
TEST(ParametricEQDynamics, RecordsTheCostOfTwentyFourDynamicBands) {
    ParametricEQModule eq;
    for (int b = 0; b < kMaxBands; ++b) {
        enableBand(eq, b, ParametricEQModule::defaultFreqFor(b), -12.0f, 1.0f);
        setLaw(eq, b, {0.0f, -40.0f, 4.0f});
        setDynamic(eq, b, true);
    }
    eq.setPlayConfigDetails(kDynChannels, 2, kSampleRate, kBlockSize);
    eq.prepareToPlay(kSampleRate, kBlockSize);
    juce::AudioBuffer<float> source(kDynChannels, kBlockSize), buffer(kDynChannels, kBlockSize);
    source.clear();
    juce::Random random(3);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < kBlockSize; ++i)
            source.setSample(ch, i, 0.4f * (random.nextFloat() - 0.5f));
    juce::MidiBuffer midi;
    constexpr int kBlocks = 2000;
    const auto start = std::chrono::steady_clock::now();
    for (int block = 0; block < kBlocks; ++block) {
        for (int ch = 0; ch < 2; ++ch)
            buffer.copyFrom(ch, 0, source, ch, 0, kBlockSize);
        eq.processBlock(buffer, midi);
    }
    const double seconds = std::chrono::duration<double>(std::chrono::steady_clock::now() - start).count();
    std::cout << "[  RECORD  ] Parametric EQ, 24 dynamic bands, stereo 48 kHz/512: " << seconds * 1.0e6 / kBlocks
              << " us per block, " << 100.0 * seconds * kSampleRate / ((double)kBlocks * kBlockSize)
              << "% of one core's real time\n";
}
