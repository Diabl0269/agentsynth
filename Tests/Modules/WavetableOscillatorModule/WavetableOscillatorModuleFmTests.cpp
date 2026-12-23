// WavetableOscillatorModuleFmTests.cpp
// The FM knob: FM 0 leaves the sound untouched, FM adds sidebands around the same pitch, it never aliases or blows up,
// its cable (a knob-only channel after Unison's) drives it like the knob, and its Ratio reads "N:1".

#include "AI/AIStateMapper/AIStateMapper.h"
#include "WavetableOscillatorModuleTestFixture.h"
#include <algorithm>
#include <cmath>
#include <tuple>
#include <vector>

namespace {

using WT = WavetableOscillatorModule;

float hzOfMidi(int note) { return 440.0f * std::pow(2.0f, ((float)note - 69.0f) / 12.0f); }

/** A settled, deterministic voice: no random start phase, one voice unless asked. */
void configureVoice(juce::AudioProcessor& m, float position, float fm, int ratio, int unison = 1) {
    setFloat(m, "position", position);
    setFloat(m, "randomPhase", 0.0f);
    setInt(m, "unison", unison);
    setFloat(m, "fmAmount", fm);
    setInt(m, "fmRatio", ratio);
}

/** Channel 0 of `buffer`, Hann-windowed, so a bin's magnitude carries no leakage from its strong neighbours. */
juce::AudioBuffer<float> hannWindowed(const juce::AudioBuffer<float>& buffer) {
    const int n = buffer.getNumSamples();
    juce::AudioBuffer<float> out(1, n);
    for (int i = 0; i < n; ++i) {
        const float w = 0.5f - 0.5f * std::cos(juce::MathConstants<float>::twoPi * (float)i / (float)n);
        out.setSample(0, i, buffer.getSample(0, i) * w);
    }
    return out;
}

/** The loudest harmonic of `hz` below 20 kHz, and the loudest bin halfway between two harmonics. Every legitimate
    component of an integer-ratio FM of a warped table is a harmonic of the note, so a fold lands in between. */
struct HarmonicSplit {
    float harmonic = 0.0f;
    float between = 0.0f;
};

HarmonicSplit splitSpectrum(const juce::AudioBuffer<float>& rendered, float hz) {
    const auto windowed = hannWindowed(rendered);
    HarmonicSplit s;
    for (int k = 1; (float)k * hz < 20000.0f; ++k) {
        s.harmonic = std::max(s.harmonic, magnitudeAt(windowed, 0, (float)k * hz, kSampleRate));
        const float mid = ((float)k + 0.5f) * hz;
        if (mid < 20000.0f)
            s.between = std::max(s.between, magnitudeAt(windowed, 0, mid, kSampleRate));
    }
    return s;
}

/** One block-by-block render driving the FM cable (channel 32) with a constant, in mono (a MIDI note) or poly (a pitch
    CV and a Gate on voice 0). Returns channel 0 of every block. */
std::vector<float> renderWithFmCable(WT& module, bool poly, float cable, int blocks) {
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b) {
        juce::AudioBuffer<float> buf(module.getTotalNumInputChannels(), kBlockSize);
        buf.clear();
        juce::MidiBuffer midi;
        if (poly) {
            juce::FloatVectorOperations::fill(buf.getWritePointer(0), 220.0f, kBlockSize);
            juce::FloatVectorOperations::fill(buf.getWritePointer(WT::kGateBase), 1.0f, kBlockSize);
        } else if (b == 0) {
            midi.addEvent(juce::MidiMessage::noteOn(1, 57, 1.0f), 0);
        }
        if (cable != 0.0f)
            juce::FloatVectorOperations::fill(buf.getWritePointer(WT::kFmCvChannel), cable, kBlockSize);
        module.processBlock(buf, midi);
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + kBlockSize);
    }
    return out;
}

double maxDiffFrom(const std::vector<float>& a, const std::vector<float>& b, size_t from) {
    double worst = 0.0;
    for (size_t i = from; i < a.size() && i < b.size(); ++i)
        worst = std::max(worst, (double)std::fabs(a[i] - b[i]));
    return worst;
}

double meanDiffFrom(const std::vector<float>& a, const std::vector<float>& b, size_t from) {
    double sum = 0.0;
    for (size_t i = from; i < a.size() && i < b.size(); ++i)
        sum += std::fabs(a[i] - b[i]);
    return sum / (double)(a.size() - from);
}

} // namespace

TEST_F(WavetableOscillatorModuleTest, FmAtZeroIsBitIdenticalWhateverTheRatio) {
    configureVoice(*module, 0.66f, 0.0f, 1, 3);
    module->prepareToPlay(kSampleRate, kBlockSize);
    const auto plain = renderNote(*module, 48, 6);

    WT other;
    configureVoice(other, 0.66f, 0.0f, 5, 3);
    other.prepareToPlay(kSampleRate, kBlockSize);
    const auto withRatio = renderNote(other, 48, 6);

    for (int ch : {0, WT::kRightBase})
        for (int i = 0; i < plain.getNumSamples(); ++i)
            ASSERT_EQ(plain.getSample(ch, i), withRatio.getSample(ch, i)) << "channel " << ch << " sample " << i;
}

TEST_F(WavetableOscillatorModuleTest, FmKeepsThePitchAndAddsHarmonicsToASine) {
    for (const int note : {36, 24}) {
        SCOPED_TRACE(note);
        const float hz = hzOfMidi(note);
        configureVoice(*module, 0.0f, 0.0f, 1);
        module->prepareToPlay(kSampleRate, kBlockSize);
        const auto clean = renderNote(*module, note, 64);

        WT fm;
        configureVoice(fm, 0.0f, 0.6f, 1);
        fm.prepareToPlay(kSampleRate, kBlockSize);
        const auto bent = renderNote(fm, note, 64);

        const auto windowedClean = hannWindowed(clean);
        const auto windowedBent = hannWindowed(bent);
        const float cleanFund = magnitudeAt(windowedClean, 0, hz, kSampleRate);
        const float bentFund = magnitudeAt(windowedBent, 0, hz, kSampleRate);
        ASSERT_GT(cleanFund, 0.05f);
        EXPECT_GT(bentFund, cleanFund * 0.5f) << "the note's own pitch stays";
        EXPECT_LT(bentFund, cleanFund * 1.2f);
        for (int k = 2; k <= 3; ++k) {
            const float cleanK = magnitudeAt(windowedClean, 0, (float)k * hz, kSampleRate);
            const float bentK = magnitudeAt(windowedBent, 0, (float)k * hz, kSampleRate);
            EXPECT_LT(cleanK, cleanFund * 0.01f) << "a sine has no harmonic " << k;
            EXPECT_GT(bentK, bentFund * 0.02f) << "FM must add harmonic " << k;
        }
        const float cleanPeak = clean.getMagnitude(0, 0, clean.getNumSamples());
        const float bentPeak = bent.getMagnitude(0, 0, bent.getNumSamples());
        EXPECT_TRUE(std::isfinite(bentPeak));
        EXPECT_LE(bentPeak, cleanPeak * 1.5f);
    }
}

namespace {

struct FmAliasCase {
    const char* name;
    int note;
    float position;
    int ratio;
    int warp; // -1 for none
};

} // namespace

class WavetableFmAliasTest
    : public WavetableOscillatorModuleTest
    , public ::testing::WithParamInterface<FmAliasCase> {};

// Integer-ratio FM of a table, warped or not, only has harmonics of the note; anything halfway between two harmonics
// is a fold. The cases are a saw low down, a high note at the top Ratio (modulator near Nyquist) and a warp with FM.
TEST_P(WavetableFmAliasTest, FullFmPutsNothingBetweenTheHarmonics) {
    const auto c = GetParam();
    configureVoice(*module, c.position, 1.0f, c.ratio);
    if (c.warp >= 0) {
        setChoice(*module, "warp", c.warp);
        setFloat(*module, "warpAmount", 0.5f);
    }
    module->prepareToPlay(kSampleRate, kBlockSize);
    const auto out = renderNote(*module, c.note, 16);

    const auto split = splitSpectrum(out, hzOfMidi(c.note));
    ASSERT_GT(split.harmonic, 0.005f) << c.name << " produced no audible signal";
    EXPECT_LT(split.between, split.harmonic * 0.05f)
        << c.name << " aliases: " << split.between << " between the harmonics vs " << split.harmonic;
    RecordProperty("between", std::to_string(split.between));
    RecordProperty("harmonic", std::to_string(split.harmonic));
}

INSTANTIATE_TEST_SUITE_P(FmCases, WavetableFmAliasTest,
                         ::testing::Values(FmAliasCase{"saw, low note, ratio 1", 36, 0.66f, 1, -1},
                                           FmAliasCase{"high note, ratio 8", 96, 0.66f, 8, -1},
                                           FmAliasCase{"Bend + 0.5 with FM", 84, 0.66f, 1,
                                                       (int)WavetableOscillatorModule::Warp::BendPlus}),
                         [](const auto& info) { return std::string("Case") + std::to_string(info.index); });

class WavetableFmBoundsTest
    : public WavetableOscillatorModuleTest
    , public ::testing::WithParamInterface<std::tuple<int, float>> {};

TEST_P(WavetableFmBoundsTest, EveryRatioAndAmountStaysFiniteAndBounded) {
    const auto [ratio, amount] = GetParam();
    for (const int note : {24, 60, 108}) {
        SCOPED_TRACE(note);
        WT m;
        configureVoice(m, 1.0f, amount, ratio, 8);
        setFloat(m, "detune", 50.0f);
        setFloat(m, "subLevel", 1.0f);
        m.prepareToPlay(kSampleRate, kBlockSize);
        const auto out = renderNote(m, note, 6);
        for (int ch : {0, WT::kRightBase}) {
            const float peak = out.getMagnitude(ch, 0, out.getNumSamples());
            EXPECT_TRUE(std::isfinite(peak)) << "channel " << ch;
            EXPECT_LT(peak, 4.0f) << "channel " << ch << " ratio " << ratio << " amount " << amount;
        }
    }
}

INSTANTIATE_TEST_SUITE_P(RatiosAndAmounts, WavetableFmBoundsTest,
                         ::testing::Combine(::testing::Range(1, 9), ::testing::Values(0.25f, 1.0f)));

TEST_F(WavetableOscillatorModuleTest, TheFmCableMovesTheSoundLikeTheKnobInMonoAndPoly) {
    for (const bool poly : {false, true}) {
        SCOPED_TRACE(poly ? "poly" : "mono");
        const auto make = [poly](float knob) {
            auto m = std::make_unique<WT>();
            configureVoice(*m, 0.0f, knob, 1);
            setBool(*m, "poly", poly);
            m->prepareToPlay(kSampleRate, kBlockSize);
            return m;
        };
        constexpr int kBlocks = 8;
        const size_t later = 4 * kBlockSize;

        const auto none = renderWithFmCable(*make(0.0f), poly, 0.0f, kBlocks);
        const auto cabled = renderWithFmCable(*make(0.0f), poly, 0.6f, kBlocks);
        const auto knob = renderWithFmCable(*make(0.6f), poly, 0.0f, kBlocks);

        EXPECT_GT(meanDiffFrom(cabled, none, later), 0.01) << "the cable alone moves the sound";
        EXPECT_LT(maxDiffFrom(cabled, knob, later), 1.0e-3) << "a cable of 0.6 is the knob at 0.6";
    }
}

TEST_F(WavetableOscillatorModuleTest, FmIsAKnobOnlyTargetOnChannel32InMonoAndPoly) {
    EXPECT_EQ(WT::kFmCvChannel, 32);
    EXPECT_EQ(WT::kNumInputs, 33);
    EXPECT_EQ(module->getInputPortLabel(32), "FM");
    EXPECT_EQ(module->mapInputChannel(32).role, PortRole::ModCV);
    EXPECT_EQ(module->getVisibleInputPortCount(), WT::kNumJacks) << "no jack on the card";
    for (const bool poly : {false, true}) {
        SCOPED_TRACE(poly ? "poly" : "mono");
        setBool(*module, "poly", poly);
        const auto targets = module->getModulationTargets();
        const auto it =
            std::find_if(targets.begin(), targets.end(), [](const auto& t) { return t.paramId == "fmAmount"; });
        ASSERT_NE(it, targets.end());
        EXPECT_EQ(it->channelIndex, 32);
        EXPECT_TRUE(it->knobOnly);
        EXPECT_EQ(it->name, "FM");
        EXPECT_EQ(module->modulationChannelForParam("fmAmount"), 32);
        EXPECT_EQ(module->mapInputChannel(32).role, PortRole::ModCV);
        EXPECT_LT(32, module->getTotalNumOutputChannels());
    }
}

TEST(WavetableFmState, AStoredNodeWithoutFmLoadsWithFmOffAndRatioOne) {
    juce::var json = juce::JSON::parse(R"({
      "nodes": [{"id": 1, "type": "Wavetable", "params": {"position": 0.5}}],
      "connections": []
    })");
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/true));
    WT* restored = nullptr;
    for (auto* n : graph.getNodes())
        if (auto* w = dynamic_cast<WT*>(n->getProcessor()))
            restored = w;
    ASSERT_NE(restored, nullptr);
    auto* fm = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(restored, "fmAmount"));
    auto* ratio = dynamic_cast<juce::AudioParameterInt*>(findParameterByID(restored, "fmRatio"));
    ASSERT_NE(fm, nullptr);
    ASSERT_NE(ratio, nullptr);
    EXPECT_FLOAT_EQ(fm->get(), 0.0f);
    EXPECT_EQ(ratio->get(), 1);
}

TEST(WavetableFmState, FmAndRatioRoundTripAndTheRatioReadsNToOne) {
    WT module;
    setFloat(module, "fmAmount", 0.4f);
    setInt(module, "fmRatio", 3);
    juce::MemoryBlock state;
    module.getStateInformation(state);
    WT restored;
    restored.setStateInformation(state.getData(), (int)state.getSize());
    auto* fm = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(&restored, "fmAmount"));
    auto* ratio = dynamic_cast<juce::AudioParameterInt*>(findParameterByID(&restored, "fmRatio"));
    ASSERT_NE(fm, nullptr);
    ASSERT_NE(ratio, nullptr);
    EXPECT_NEAR(fm->get(), 0.4f, 0.01f);
    EXPECT_EQ(ratio->get(), 3);
    EXPECT_EQ(ratio->getCurrentValueAsText(), "3:1");
    const juce::AudioProcessorParameter& asHostSees = *ratio;
    EXPECT_FLOAT_EQ(asHostSees.getValueForText("5:1"), ratio->convertTo0to1(5.0f));
}
