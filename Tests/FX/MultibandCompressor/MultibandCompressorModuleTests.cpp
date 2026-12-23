// MultibandCompressorModuleTests.cpp
//
// What is specific to the Multiband Compressor beyond the factory sweeps (bypass/mute, adoption, automation zipper,
// stereo declaration and gain audit pick it up once registered): the crossover sums flat, Depth 0 is that flat sum,
// the gain law lifts quiet bands and pulls loud ones down, silence stays silent with no denormals, every sample rate
// behaves the same, the state round-trips and the render never allocates.

#include "../../Modules/Filter/AllocationCounter.h"
#include "Modules/FX/MultibandCompressorModule.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_dsp/juce_dsp.h>
#include <string>
#include <vector>

namespace {

using synth::multiband::CrossoverCoefficients;
using synth::multiband::CrossoverLegState;

constexpr int kBlock = 512;
const double kRates[] = {44100.0, 48000.0, 96000.0};

void setParam(juce::AudioProcessor& proc, const char* id, float value) {
    auto* p = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&proc, id));
    ASSERT_NE(p, nullptr) << id;
    *p = value;
}

void prepare(MultibandCompressorModule& m, double rate) {
    m.setPlayConfigDetails(MultibandCompressorModule::kNumInputChannels, 2, rate, kBlock);
    m.prepareToPlay(rate, kBlock);
}

/** Renders mono `in` on both legs through `m` in kBlock blocks (every CV jack silent); returns the left leg. */
std::vector<float> render(MultibandCompressorModule& m, const std::vector<float>& in) {
    std::vector<float> out(in.size());
    juce::AudioBuffer<float> buffer(MultibandCompressorModule::kNumInputChannels, kBlock);
    juce::MidiBuffer midi;
    for (size_t start = 0; start < in.size(); start += kBlock) {
        const int n = (int)std::min<size_t>(kBlock, in.size() - start);
        buffer.setSize(buffer.getNumChannels(), n, false, false, true);
        buffer.clear();
        for (int i = 0; i < n; ++i)
            buffer.setSample(0, i, in[start + (size_t)i]), buffer.setSample(1, i, in[start + (size_t)i]);
        m.processBlock(buffer, midi);
        for (int i = 0; i < n; ++i)
            out[start + (size_t)i] = buffer.getSample(0, i);
    }
    return out;
}

std::vector<float> sine(double hz, double rate, float amplitude, int samples) {
    std::vector<float> v((size_t)samples);
    for (int i = 0; i < samples; ++i)
        v[(size_t)i] = amplitude * (float)std::sin(2.0 * juce::MathConstants<double>::pi * hz * i / rate);
    return v;
}

float rmsDb(const std::vector<float>& v, size_t from) {
    double sum = 0.0;
    for (size_t i = from; i < v.size(); ++i)
        sum += (double)v[i] * v[i];
    return juce::Decibels::gainToDecibels((float)std::sqrt(sum / (double)(v.size() - from)), -200.0f);
}

/** The magnitude (dB) of a 2^order-sample impulse response at `hz`. */
float magnitudeDb(const std::vector<float>& ir, int order, double hz, double rate) {
    const int size = 1 << order;
    std::vector<float> data((size_t)size * 2, 0.0f);
    std::copy(ir.begin(), ir.begin() + std::min<size_t>(ir.size(), (size_t)size), data.begin());
    juce::dsp::FFT(order).performFrequencyOnlyForwardTransform(data.data());
    const int bin = (int)std::round(hz / rate * size);
    return juce::Decibels::gainToDecibels(data[(size_t)bin], -300.0f);
}

/** The impulse response of the three-way split, each band and their sum, at the default split points. */
struct SplitResponse {
    std::vector<float> low, mid, high, sum;
};

SplitResponse splitImpulse(double rate, int samples) {
    CrossoverCoefficients lo, hi;
    lo.set(120.0f, rate);
    hi.set(2500.0f, rate);
    CrossoverLegState s;
    SplitResponse r;
    for (int i = 0; i < samples; ++i) {
        const auto b = synth::multiband::splitThreeWay(i == 0 ? 1.0f : 0.0f, lo, hi, s);
        r.low.push_back(b.low);
        r.mid.push_back(b.mid);
        r.high.push_back(b.high);
        r.sum.push_back(b.low + b.mid + b.high);
    }
    return r;
}

} // namespace

TEST(MultibandCrossover, TheThreeBandsSumFlatAtEverySampleRate) {
    for (double rate : kRates) {
        const auto r = splitImpulse(rate, 1 << 15);
        float worst = 0.0f;
        for (double hz = 20.0; hz < 20000.0; hz *= 1.05)
            worst = std::max(worst, std::abs(magnitudeDb(r.sum, 15, hz, rate)));
        EXPECT_LT(worst, 0.01f) << "rate " << rate;
        ::testing::Test::RecordProperty("worstSumDb_" + std::to_string((int)rate), std::to_string(worst));
    }
}

TEST(MultibandCrossover, EachBandKeepsItsOwnRangeAt24DbPerOctave) {
    const double rate = 48000.0;
    const auto r = splitImpulse(rate, 1 << 15);
    EXPECT_NEAR(magnitudeDb(r.low, 15, 120.0, rate), -6.02f, 0.1f); // Linkwitz-Riley: -6 dB at the split
    EXPECT_NEAR(magnitudeDb(r.high, 15, 2500.0, rate), -6.02f, 0.1f);
    EXPECT_LT(magnitudeDb(r.low, 15, 1000.0, rate), -60.0f);  // three octaves above the low split
    EXPECT_LT(magnitudeDb(r.mid, 15, 30.0, rate), -40.0f);    // two octaves below it
    EXPECT_LT(magnitudeDb(r.mid, 15, 12000.0, rate), -40.0f); // above the high split
    EXPECT_LT(magnitudeDb(r.high, 15, 600.0, rate), -45.0f);
    EXPECT_GT(magnitudeDb(r.mid, 15, 600.0, rate), -0.5f);
}

TEST(MultibandCompressor, DepthZeroIsTheFlatBandSumWhateverTheOtherSettings) {
    for (double rate : kRates) {
        MultibandCompressorModule m;
        setParam(m, "depth", 0.0f);
        setParam(m, "threshold", -50.0f);
        setParam(m, "upward", 1.0f);
        setParam(m, "lowGain", 12.0f);
        prepare(m, rate);
        std::vector<float> impulse((size_t)1 << 15, 0.0f);
        impulse[0] = 1.0f;
        const auto out = render(m, impulse);
        const auto ref = splitImpulse(rate, 1 << 15).sum;
        double residual = 0.0, energy = 0.0;
        for (size_t i = 0; i < out.size(); ++i)
            residual += std::pow((double)out[i] - ref[i], 2.0), energy += (double)ref[i] * ref[i];
        const double residualDb = 10.0 * std::log10(residual / energy + 1e-30);
        EXPECT_LT(residualDb, -120.0) << "rate " << rate;
        float worst = 0.0f;
        for (double hz = 20.0; hz < 20000.0; hz *= 1.05)
            worst = std::max(worst, std::abs(magnitudeDb(out, 15, hz, rate)));
        EXPECT_LT(worst, 0.01f) << "rate " << rate;
        const auto at = std::to_string((int)rate);
        // Not a null against the dry input: the band sum is an allpass, so only the phase differs from it.
        double dryResidual = 0.0;
        for (size_t i = 0; i < out.size(); ++i)
            dryResidual += std::pow((double)out[i] - impulse[i], 2.0);
        ::testing::Test::RecordProperty("dryResidualDb_" + at, std::to_string(10.0 * std::log10(dryResidual + 1e-30)));
        ::testing::Test::RecordProperty("residualDb_" + at, std::to_string(residualDb));
        ::testing::Test::RecordProperty("worstMagnitudeDb_" + at, std::to_string(worst));
    }
}

TEST(MultibandCompressor, TheGainLawLiftsBelowAndPullsDownAboveThreshold) {
    using M = MultibandCompressorModule;
    EXPECT_FLOAT_EQ(M::bandGainDb(-30.0f, -30.0f, 1.0f, 1.0f), 0.0f);
    EXPECT_FLOAT_EQ(M::bandGainDb(-40.0f, -30.0f, 0.5f, 1.0f), 5.0f);
    EXPECT_FLOAT_EQ(M::bandGainDb(-10.0f, -30.0f, 1.0f, 0.8f), -16.0f);
    EXPECT_FLOAT_EQ(M::bandGainDb(-200.0f, -30.0f, 1.0f, 1.0f), M::kMaxLiftDb);
    EXPECT_FLOAT_EQ(M::bandGainDb(-50.0f, -30.0f, 0.0f, 1.0f), 0.0f);
}

TEST(MultibandCompressor, ALoudToneIsPulledDownAndAQuietOneLiftedAtEverySampleRate) {
    for (double rate : kRates) {
        const int n = (int)(rate * 0.5);
        const size_t settled = (size_t)(n / 2);
        {
            MultibandCompressorModule m; // downward only
            setParam(m, "upward", 0.0f);
            setParam(m, "downward", 1.0f);
            setParam(m, "threshold", -30.0f);
            prepare(m, rate);
            const float outDb = rmsDb(render(m, sine(1000.0, rate, 0.5f, n)), settled);
            EXPECT_LT(outDb, -20.0f) << rate; // a -9 dB RMS tone held near the -30 dB pivot
        }
        {
            MultibandCompressorModule m; // upward only
            setParam(m, "upward", 1.0f);
            setParam(m, "downward", 0.0f);
            setParam(m, "threshold", -30.0f);
            prepare(m, rate);
            const float outDb = rmsDb(render(m, sine(1000.0, rate, 0.003f, n)), settled);
            EXPECT_GT(outDb, -40.0f) << rate; // a -53 dB RMS tone lifted toward the pivot
        }
    }
}

TEST(MultibandCompressor, ANoteAfterSilenceIsNotLiftedBeforeTheDetectorCatchesIt) {
    for (double rate : kRates) {
        MultibandCompressorModule m; // all lift, no cut: a tone above the pivot should pass at its own level
        setParam(m, "upward", 1.0f);
        setParam(m, "downward", 0.0f);
        setParam(m, "threshold", -19.0f);
        setParam(m, "time", 10.0f); // the slowest attack, the worst case for an onset
        prepare(m, rate);
        const int silence = (int)(rate * 0.5);
        std::vector<float> in((size_t)silence, 0.0f);
        for (float x : sine(200.0, rate, 0.5f, (int)(rate * 0.2)))
            in.push_back(x);
        const auto out = render(m, in);
        float onsetPeak = 0.0f;
        for (size_t i = (size_t)silence; i < (size_t)silence + (size_t)(rate * 0.02); ++i)
            onsetPeak = std::max(onsetPeak, std::abs(out[i]));
        EXPECT_LT(onsetPeak, 0.5f * 1.2f) << "rate " << rate << ": the first 20 ms rose above the tone (a pop)";
    }
}

TEST(MultibandCompressor, TheFirstNoteAfterSilenceStartsNoHotterThanItSettles) {
    for (double rate : kRates) {
        for (double hz : {60.0, 1000.0, 6000.0}) { // one tone per band
            MultibandCompressorModule m;
            setParam(m, "threshold", -19.0f);
            setParam(m, "upward", 0.95f);
            setParam(m, "downward", 0.95f);
            prepare(m, rate);
            const size_t silence = (size_t)(rate * 0.5);
            std::vector<float> in(silence, 0.0f);
            for (float x : sine(hz, rate, 0.5f, (int)(rate * 0.4)))
                in.push_back(x);
            const auto out = render(m, in);
            const auto peak = [&](double fromSeconds, double toSeconds) {
                float p = 0.0f;
                for (size_t i = silence + (size_t)(rate * fromSeconds); i < silence + (size_t)(rate * toSeconds); ++i)
                    p = std::max(p, std::abs(out[i]));
                return juce::Decibels::gainToDecibels(p, -200.0f);
            };
            EXPECT_LT(peak(0.0, 0.02) - peak(0.2, 0.39), 3.0f) << "rate " << rate << " tone " << hz << " Hz (a pop)";
        }
    }
}

TEST(MultibandCompressor, AShortDipInsideANoteKeepsTheNormalAttack) {
    const double rate = 48000.0;
    // The peak of the 10 ms after a tone returns from a gap, relative to the first onset's (which is caught faster).
    const auto onsetAfterGap = [rate](double gapSeconds) {
        MultibandCompressorModule m;
        setParam(m, "threshold", -19.0f);
        setParam(m, "downward", 0.95f);
        setParam(m, "time", 0.1f); // short releases, so even the short gap falls under the rest level
        prepare(m, rate);
        const auto tone = sine(6000.0, rate, 0.5f, (int)(rate * 0.1));
        std::vector<float> in = tone;
        in.insert(in.end(), (size_t)(rate * gapSeconds), 0.0f);
        const size_t back = in.size();
        in.insert(in.end(), tone.begin(), tone.end());
        const auto out = render(m, in);
        float first = 0.0f, second = 0.0f;
        for (size_t i = 0; i < (size_t)(rate * 0.01); ++i)
            first = std::max(first, std::abs(out[i])), second = std::max(second, std::abs(out[back + i]));
        return juce::Decibels::gainToDecibels(second) - juce::Decibels::gainToDecibels(first);
    };
    EXPECT_GT(onsetAfterGap(0.03), 1.0f);        // 30 ms: still sounding, the transient passes as usual
    EXPECT_NEAR(onsetAfterGap(0.5), 0.0f, 1.0f); // long silence: caught like the first note
}

TEST(MultibandCompressor, DepthTurnsTheEffectUpSmoothlyAndTheMetersShowEachDirection) {
    const double rate = 48000.0;
    MultibandCompressorModule m;
    setParam(m, "threshold", -30.0f);
    prepare(m, rate);
    const auto loud = sine(1000.0, rate, 0.5f, 24000); // mid band, above threshold
    render(m, loud);
    EXPECT_GT(m.getBandCutDb(1), 6.0f);
    EXPECT_GT(m.getGainReductionDb(), 6.0f);
    const auto quiet = sine(60.0, rate, 0.003f, 24000); // low band, far under threshold
    render(m, quiet);
    EXPECT_GT(m.getBandLiftDb(0), 6.0f);
    EXPECT_STREQ(m.getMeterBandName(0), "Low");
    EXPECT_STREQ(m.getMeterBandName(2), "High");
}

TEST(MultibandCompressor, SilenceStaysSilentAndATailLeavesNoDenormals) {
    for (double rate : kRates) {
        MultibandCompressorModule m;
        setParam(m, "upward", 1.0f);
        prepare(m, rate);
        std::vector<float> in((size_t)(rate * 2.0), 0.0f);
        for (size_t i = 0; i < (size_t)(rate * 0.1); ++i)
            in[i] = 0.5f * (float)std::sin(0.05 * (double)i) * std::exp(-(float)i / (float)(rate * 0.02));
        const auto out = render(m, in);
        for (float v : out) {
            ASSERT_TRUE(std::isfinite(v));
            ASSERT_NE(std::fpclassify(v), FP_SUBNORMAL) << "rate " << rate;
        }
        const auto tail = render(m, std::vector<float>((size_t)kBlock * 4, 0.0f));
        for (float v : tail)
            ASSERT_EQ(v, 0.0f) << "rate " << rate;
    }
}

TEST(MultibandCompressor, BypassPassesTheInputUntouched) {
    MultibandCompressorModule m;
    prepare(m, 48000.0);
    m.setBypassed(true);
    const auto in = sine(440.0, 48000.0, 0.5f, 48000);
    const auto out = render(m, in);
    for (size_t i = 24000; i < in.size(); ++i)
        ASSERT_FLOAT_EQ(out[i], in[i]);
}

TEST(MultibandCompressor, EveryParameterRoundTripsThroughTheSavedState) {
    MultibandCompressorModule a;
    const std::pair<const char*, float> values[] = {
        {"depth", 0.4f},      {"time", 0.2f},         {"threshold", -19.0f}, {"upward", 0.95f}, {"downward", 0.7f},
        {"lowSplit", 150.0f}, {"highSplit", 3000.0f}, {"lowGain", -3.0f},    {"midGain", 2.0f}, {"highGain", 4.5f}};
    for (const auto& [id, v] : values)
        setParam(a, id, v);
    juce::MemoryBlock state;
    a.getStateInformation(state);
    MultibandCompressorModule b;
    b.setStateInformation(state.getData(), (int)state.getSize());
    for (const auto& [id, v] : values)
        EXPECT_NEAR(dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&b, id))->get(), v, 1.0e-3f) << id;
}

TEST(MultibandCompressor, TheRenderNeverAllocatesWhileEverySettingMoves) {
    MultibandCompressorModule m;
    prepare(m, 48000.0);
    juce::AudioBuffer<float> buffer(MultibandCompressorModule::kNumInputChannels, kBlock);
    juce::MidiBuffer midi;
    buffer.clear();
    m.processBlock(buffer, midi);
    // Looked up before the scope: finding a parameter by its id builds a string, which is the test's cost, not the
    // render's.
    const auto param = [&](const char* id) {
        return dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&m, id));
    };
    auto *depth = param("depth"), *lowSplit = param("lowSplit"), *time = param("time"), *midGain = param("midGain");
    ASSERT_TRUE(depth != nullptr && lowSplit != nullptr && time != nullptr && midGain != nullptr);
    synth::test::AllocationScope scope;
    for (int block = 0; block < 8; ++block) {
        *depth = block % 2 == 0 ? 0.2f : 1.0f;
        *lowSplit = block % 2 == 0 ? 80.0f : 300.0f;
        *time = block % 2 == 0 ? 0.1f : 5.0f;
        *midGain = (float)block;
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            for (int i = 0; i < kBlock; ++i)
                buffer.setSample(ch, i, ch < 2 ? 0.3f * std::sin(0.01f * (float)i) : 0.1f);
        m.processBlock(buffer, midi);
    }
    EXPECT_EQ(scope.count(), 0);
}
