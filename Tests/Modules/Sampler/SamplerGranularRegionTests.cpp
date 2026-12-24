// SamplerGranularRegionTests.cpp
// Where Granular grains read inside the Start..End region. A ramp source holds its own position, so the ratio of its
// render to a constant source's is the mean position the grains read, as a fraction of the file.

#include "../../TestAudioHelpers.h"
#include "Modules/SamplerModule.h"
#include "SamplerTestWavs.h"
#include <gtest/gtest.h>

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;
constexpr int kBlocks = 8;
constexpr int kFrames = 441000; // 10 s, so a grain's own travel is under 1 % of the file

struct Render {
    double sum = 0.0;
    double sumSquares = 0.0;
};

void setParam(SamplerModule& module, const char* id, float value) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

using Setup = std::function<void(SamplerModule&)>;

Render render(const sampler_test::Generator& source, const Setup& setup, bool chord) {
    SamplerModule module;
    module.prepareToPlay(kRate, kBlock);
    module.seedGrainRandom(7);
    setParam(module, "playMode", (float)SamplerModule::kModeGranular);
    setParam(module, "spray", 0.0f);
    module.installSample(sampler_test::makeSample(kFrames, 1, kRate, source), false);
    if (chord)
        module.setMidiInputWired(true);
    setup(module);
    Render result;
    for (int b = 0; b < kBlocks; ++b) {
        juce::AudioBuffer<float> block(SamplerModule::kNumChannels, kBlock);
        block.clear();
        juce::MidiBuffer midi;
        if (chord && b == 0) {
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
            midi.addEvent(juce::MidiMessage::noteOn(1, 67, 1.0f), 0);
        }
        module.processBlock(block, midi);
        for (int i = 0; i < kBlock; ++i) {
            const double x = (double)block.getSample(0, i);
            EXPECT_TRUE(std::isfinite(x));
            result.sum += x;
            result.sumSquares += x * x;
        }
    }
    return result;
}

double meanReadPosition(const Setup& setup, bool chord = false) {
    const auto ramp = render([](int, int i) { return (float)i / (float)(kFrames - 1); }, setup, chord);
    const auto flat = render([](int, int) { return 1.0f; }, setup, chord);
    EXPECT_GT(flat.sum, 1.0) << "the case must make sound";
    return flat.sum > 0.0 ? ramp.sum / flat.sum : -1.0;
}

Setup region(float start, float end) {
    return [start, end](SamplerModule& m) {
        setParam(m, "start", start);
        setParam(m, "end", end);
    };
}

} // namespace

// Regression test for FRO3246: with End below 100 % grains read around Start x End, not Start.
TEST(SamplerGranularRegion, GrainsStartAtStartWhenEndIsPulledIn) {
    EXPECT_NEAR(meanReadPosition(region(0.4f, 0.5f)), 0.404, 0.006);
}

TEST(SamplerGranularRegion, GrainsStartAtStartWithAChord) {
    EXPECT_NEAR(meanReadPosition(region(0.4f, 0.5f), true), 0.405, 0.008);
}

TEST(SamplerGranularRegion, ScanTravelsFromStartInsideTheRegion) {
    const double centre = meanReadPosition([](SamplerModule& m) {
        setParam(m, "start", 0.45f);
        setParam(m, "end", 0.5f);
        setParam(m, "scan", 200.0f);
    });
    EXPECT_GT(centre, 0.45);
    EXPECT_LT(centre, 0.5);
}

TEST(SamplerGranularRegion, AnEmptyRegionIsSilentAndFinite) {
    for (const auto& empty : {region(0.0f, 0.0f), region(0.6f, 0.4f), region(0.5f, 0.5f)}) {
        const auto out = render([](int, int) { return 1.0f; }, empty, false);
        EXPECT_EQ(out.sumSquares, 0.0);
    }
}
