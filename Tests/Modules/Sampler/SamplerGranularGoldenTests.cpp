// SamplerGranularGoldenTests.cpp
// Pins the Sampler's Granular render (one grain cloud, Hann grains) to values recorded from the engine before it
// gained pitch spread, stereo spread, scan, grain shapes and chords. Spray is 0 in every case, so the render is
// deterministic whatever seed juce::Random picked. A saved project must keep rendering exactly this.
//
// Each case keeps a full-length checksum (sum of |x| and of x^2 per channel) and every kStride-th sample of both
// channels. To re-record after an intended change, run the Tests binary with SAMPLER_GOLDEN_DUMP=1 and paste the
// printed tables; never re-record to make a regression pass.

#include "../../TestAudioHelpers.h"
#include "Modules/SamplerModule.h"
#include "SamplerTestWavs.h"
#include <cstdio>
#include <gtest/gtest.h>
#include <string>

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;
constexpr int kBlocks = 8;
constexpr int kStride = 97;
// kTriggered was recorded on x86 and the other values on arm64; the two round the float grain math differently in the
// last bits (about 1e-6).
constexpr double kTolerance = 1e-5;
constexpr int kPicked = (kBlock * kBlocks + kStride - 1) / kStride;

struct Golden {
    double absSum[2];
    double sqSum[2];
    float left[kPicked];
    float right[kPicked];
};

void setParam(SamplerModule& module, const char* id, float value) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

// A stereo source whose legs differ, so a swapped or summed leg shows.
synth::sampler::SampleData::Ptr stereoSource() {
    return sampler_test::makeSample(30000, 2, 48000.0, [](int ch, int i) {
        const float t = (float)i / 48000.0f;
        return ch == 0 ? 0.6f * std::sin(juce::MathConstants<float>::twoPi * 220.0f * t)
                       : 0.4f * std::sin(juce::MathConstants<float>::twoPi * 331.0f * t) + 0.1f;
    });
}

std::unique_ptr<SamplerModule> granularModule() {
    auto module = std::make_unique<SamplerModule>();
    module->prepareToPlay(kRate, kBlock);
    setParam(*module, "playMode", (float)SamplerModule::kModeGranular);
    setParam(*module, "spray", 0.0f);
    return module;
}

using BlockInput = std::function<void(int block, juce::AudioBuffer<float>&, juce::MidiBuffer&)>;

juce::AudioBuffer<float> renderBlocks(SamplerModule& module, const BlockInput& input) {
    juce::AudioBuffer<float> out(2, kBlock * kBlocks);
    for (int b = 0; b < kBlocks; ++b) {
        juce::AudioBuffer<float> block(SamplerModule::kNumChannels, kBlock);
        block.clear();
        juce::MidiBuffer midi;
        if (input)
            input(b, block, midi);
        module.processBlock(block, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom(ch, b * kBlock, block, ch, 0, kBlock);
    }
    return out;
}

// A float as a C++ literal that reads back exactly: "-0.25f", "0.0f", "1e-05f".
std::string floatLiteral(float v) {
    char text[32];
    std::snprintf(text, sizeof(text), "%.9g", v);
    std::string s(text);
    if (s.find_first_of(".en") == std::string::npos)
        s += ".0";
    return s + "f";
}

void dump(const char* name, const juce::AudioBuffer<float>& out) {
    std::printf("// %s\n{{", name);
    for (int ch = 0; ch < 2; ++ch) {
        double a = 0.0;
        for (int i = 0; i < out.getNumSamples(); ++i)
            a += std::abs((double)out.getSample(ch, i));
        std::printf("%.17g%s", a, ch == 0 ? ", " : "}, {");
    }
    for (int ch = 0; ch < 2; ++ch) {
        double s = 0.0;
        for (int i = 0; i < out.getNumSamples(); ++i)
            s += (double)out.getSample(ch, i) * (double)out.getSample(ch, i);
        std::printf("%.17g%s", s, ch == 0 ? ", " : "},\n");
    }
    for (int ch = 0; ch < 2; ++ch) {
        std::printf(" {");
        for (int k = 0; k < kPicked; ++k)
            std::printf("%s%s", floatLiteral(out.getSample(ch, k * kStride)).c_str(), k + 1 < kPicked ? ", " : "");
        std::printf("}%s", ch == 0 ? ",\n" : "},\n");
    }
}

void expectGolden(const char* name, const juce::AudioBuffer<float>& out, const Golden& golden) {
    // A failing case prints its tables too, so a run on another machine (CI) shows what it rendered.
    const juce::ScopeGuard dumpTables{[&] {
        if (::testing::Test::HasFailure() ||
            juce::SystemStats::getEnvironmentVariable("SAMPLER_GOLDEN_DUMP", {}).isNotEmpty())
            dump(name, out);
    }};
    EXPECT_GT(TestAudioHelpers::computeRMS(out, 0), 1e-3f) << name << ": the case must make sound";
    for (int ch = 0; ch < 2; ++ch) {
        double a = 0.0, s = 0.0;
        for (int i = 0; i < out.getNumSamples(); ++i) {
            const double x = (double)out.getSample(ch, i);
            a += std::abs(x);
            s += x * x;
        }
        EXPECT_NEAR(a, golden.absSum[ch], kTolerance * std::max(1.0, golden.absSum[ch])) << name << " ch " << ch;
        EXPECT_NEAR(s, golden.sqSum[ch], kTolerance * std::max(1.0, golden.sqSum[ch])) << name << " ch " << ch;
    }
    for (int k = 0; k < kPicked; ++k) {
        ASSERT_NEAR(out.getSample(0, k * kStride), golden.left[k], (float)kTolerance)
            << name << " L at " << k * kStride;
        ASSERT_NEAR(out.getSample(1, k * kStride), golden.right[k], (float)kTolerance)
            << name << " R at " << k * kStride;
    }
}

// The recorded values (see the file comment).
#include "SamplerGranularGoldenValues.inc"

} // namespace

// Free-running, a 48 kHz stereo file on a 44.1 kHz engine (a fractional read rate), pitched up 3.5 semitones.
TEST(SamplerGranularGolden, FreeRunStereoPitchedCloud) {
    auto module = granularModule();
    module->installSample(stereoSource(), false);
    setParam(*module, "pitch", 3.5f);
    setParam(*module, "density", 40.0f);
    setParam(*module, "grainSize", 60.0f);
    setParam(*module, "start", 0.25f);
    expectGolden("kFreeRun", renderBlocks(*module, {}), kFreeRun);
}

// A trigger cable gates the cloud (open for three blocks, then closed: the release fade), grains read
// backwards, Start 0.3 and End pulled in to 0.6 (grains wrap at the region end), pitched down with Fine.
TEST(SamplerGranularGolden, TriggeredReversedRegion) {
    auto module = granularModule();
    module->installSample(stereoSource(), false);
    setParam(*module, "reverse", 1.0f);
    setParam(*module, "start", 0.3f);
    setParam(*module, "end", 0.6f);
    setParam(*module, "pitch", -5.0f);
    setParam(*module, "fine", 23.0f);
    setParam(*module, "density", 25.0f);
    setParam(*module, "grainSize", 90.0f);
    const auto gate = [](int block, juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) {
        const float level = (block >= 1 && block < 4) ? 1.0f : 0.0f;
        for (int i = 0; i < kBlock; ++i)
            buffer.setSample(SamplerModule::kTriggerCh, i, (block == 1 && i < 200) ? 0.0f : level);
    };
    expectGolden("kTriggered", renderBlocks(*module, gate), kTriggered);
}

// Density 100 with 500 ms grains: the 24-grain pool runs out and new grains are dropped.
TEST(SamplerGranularGolden, PoolExhaustionDropsGrains) {
    auto module = granularModule();
    module->installSample(stereoSource(), false);
    setParam(*module, "density", 100.0f);
    setParam(*module, "grainSize", 500.0f);
    setParam(*module, "end", 0.8f);
    setParam(*module, "start", 0.7f);
    expectGolden("kExhausted", renderBlocks(*module, {}), kExhausted);
}

namespace {

// Two overlapping notes over a MIDI cable: the second retriggers the one cloud at its own pitch, the first's
// Note-Off is ignored while the second is held, and the last Note-Off fades the cloud out.
juce::AudioBuffer<float> renderOverlappingNotes(SamplerModule& module) {
    module.setMidiInputWired(true);
    setParam(module, "density", 30.0f);
    setParam(module, "grainSize", 70.0f);
    setParam(module, "start", 0.4f);
    return renderBlocks(module, [](int block, juce::AudioBuffer<float>&, juce::MidiBuffer& midi) {
        if (block == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 10);
        if (block == 1)
            midi.addEvent(juce::MidiMessage::noteOn(1, 67, 1.0f), 300);
        if (block == 3)
            midi.addEvent(juce::MidiMessage::noteOff(1, 60), 100);
        if (block == 5)
            midi.addEvent(juce::MidiMessage::noteOff(1, 67), 400);
    });
}

} // namespace

// With Chords off (a project saved before it existed) the notes play the one cloud.
TEST(SamplerGranularGolden, OverlappingMidiNotesPlayOneRetriggeredCloud) {
    auto module = granularModule();
    module->installSample(stereoSource(), false);
    setParam(*module, "chords", 0.0f);
    expectGolden("kOverlapping", renderOverlappingNotes(*module), kOverlapping);
}

// An old project's Sampler (saved before Chords existed) plays overlapping notes as one retriggered cloud, exactly as
// it did: a trusted stored node without the key restores Chords off.
TEST(SamplerGranularGolden, OldStoredNodeWithoutChordsKeepsOneCloud) {
    auto module = granularModule();
    module->installSample(stereoSource(), false);
    module->applyStoredParamDefaults(juce::NamedValueSet(), /*trusted=*/true);
    EXPECT_FALSE(findParameterByID(module.get(), "chords")->getValue() > 0.5f);
    expectGolden("kOverlapping", renderOverlappingNotes(*module), kOverlapping);
}

// The same through a binary state blob without the key (a plugin host's saved state).
TEST(SamplerGranularGolden, OldStateBlobWithoutChordsKeepsOneCloud) {
    juce::MemoryBlock blob;
    {
        SamplerModule saved;
        saved.getStateInformation(blob);
    }
    auto xml = juce::AudioProcessor::getXmlFromBinary(blob.getData(), (int)blob.getSize());
    ASSERT_NE(xml, nullptr);
    ASSERT_TRUE(xml->hasAttribute("chords"));
    xml->removeAttribute("chords");
    juce::MemoryBlock old;
    juce::AudioProcessor::copyXmlToBinary(*xml, old);

    auto module = granularModule();
    module->setStateInformation(old.getData(), (int)old.getSize());
    setParam(*module, "playMode", (float)SamplerModule::kModeGranular);
    setParam(*module, "spray", 0.0f);
    module->installSample(stereoSource(), false);
    EXPECT_FALSE(findParameterByID(module.get(), "chords")->getValue() > 0.5f);
    expectGolden("kOverlapping", renderOverlappingNotes(*module), kOverlapping);
}

// A model-authored patch (untrusted) is a new Sampler: it keeps Chords on, the new default.
TEST(SamplerGranularGolden, UntrustedPatchKeepsTheChordsDefault) {
    SamplerModule module;
    module.applyStoredParamDefaults(juce::NamedValueSet(), /*trusted=*/false);
    EXPECT_TRUE(findParameterByID(&module, "chords")->getValue() > 0.5f);
    SamplerModule stored;
    juce::NamedValueSet withKey;
    withKey.set("chords", true);
    stored.applyStoredParamDefaults(withKey, /*trusted=*/true);
    EXPECT_TRUE(findParameterByID(&stored, "chords")->getValue() > 0.5f) << "a saved Chords on stays on";
}
