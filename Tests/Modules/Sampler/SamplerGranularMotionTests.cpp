// SamplerGranularMotionTests.cpp
// The Sampler's Granular motion controls: Pitch Spread, Stereo Spread, Scan, Grain Shape and MIDI chords (one grain
// cloud per held note). Spray is 0 and the grain draws are seeded, so every render repeats.

#include "../../TestAudioHelpers.h"
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/SamplerModule.h"
#include "SamplerTestWavs.h"
#include <gtest/gtest.h>

namespace {

constexpr double kMotionRate = 44100.0;
constexpr int kMotionBlock = 512;

void setMotionParam(SamplerModule& module, const char* id, float value) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

synth::sampler::SampleData::Ptr sineSource(float hz, int frames = 88200) {
    return sampler_test::makeSample(frames, 1, kMotionRate, [hz](int, int i) {
        return 0.5f * std::sin(juce::MathConstants<float>::twoPi * hz * (float)i / (float)kMotionRate);
    });
}

// A granular Sampler on a MIDI cable, grains 80 ms at 40 a second, no spray.
std::unique_ptr<SamplerModule> motionModule(synth::sampler::SampleData::Ptr sample) {
    auto module = std::make_unique<SamplerModule>();
    module->prepareToPlay(kMotionRate, kMotionBlock);
    module->installSample(sample, false);
    module->seedGrainRandom(42);
    module->setMidiInputWired(true);
    setMotionParam(*module, "playMode", (float)SamplerModule::kModeGranular);
    setMotionParam(*module, "spray", 0.0f);
    setMotionParam(*module, "density", 40.0f);
    setMotionParam(*module, "grainSize", 80.0f);
    setMotionParam(*module, "level", 1.0f);
    return module;
}

using MidiAt = std::function<void(int block, juce::MidiBuffer&)>;
using BlockHook = std::function<void(int block)>;

juce::AudioBuffer<float> renderMotion(SamplerModule& module, int blocks, const MidiAt& midiAt,
                                      const BlockHook& before = {}) {
    juce::AudioBuffer<float> out(2, blocks * kMotionBlock);
    for (int b = 0; b < blocks; ++b) {
        if (before)
            before(b);
        juce::AudioBuffer<float> block(SamplerModule::kNumChannels, kMotionBlock);
        block.clear();
        juce::MidiBuffer midi;
        if (midiAt)
            midiAt(b, midi);
        module.processBlock(block, midi);
        for (int ch = 0; ch < 2; ++ch)
            out.copyFrom(ch, b * kMotionBlock, block, ch, 0, kMotionBlock);
    }
    return out;
}

MidiAt notesOnAtStart(std::vector<int> notes) {
    return [notes](int block, juce::MidiBuffer& midi) {
        if (block == 0)
            for (const int n : notes)
                midi.addEvent(juce::MidiMessage::noteOn(1, n, 1.0f), 0);
    };
}

// Goertzel power of `hz` over [from, to) of channel 0, normalised by the window length.
double powerAt(const juce::AudioBuffer<float>& x, double hz, int from, int to) {
    const double w = juce::MathConstants<double>::twoPi * hz / kMotionRate;
    const double coeff = 2.0 * std::cos(w);
    double s1 = 0.0, s2 = 0.0;
    for (int i = from; i < to; ++i) {
        const double s0 = (double)x.getSample(0, i) + coeff * s1 - s2;
        s2 = s1;
        s1 = s0;
    }
    const double n = (double)(to - from);
    return (s1 * s1 + s2 * s2 - coeff * s1 * s2) / (n * n);
}

float maxStep(const juce::AudioBuffer<float>& x, int ch, int from, int to) {
    float m = 0.0f;
    for (int i = juce::jmax(1, from); i < to; ++i)
        m = std::max(m, std::abs(x.getSample(ch, i) - x.getSample(ch, i - 1)));
    return m;
}

double rmsOf(const juce::AudioBuffer<float>& x, int ch, int from, int to) {
    double s = 0.0;
    for (int i = from; i < to; ++i)
        s += (double)x.getSample(ch, i) * x.getSample(ch, i);
    return std::sqrt(s / (double)(to - from));
}

} // namespace

// Spray scatters the grain start phases, so each note is a smooth peak about its pitch rather than a comb of the
// grain rate; the power is summed over +-10 Hz.
TEST(SamplerGranularMotion, ThreeHeldNotesPlayThreePitches) {
    auto module = motionModule(sineSource(440.0f));
    setMotionParam(*module, "spray", 0.3f);
    const auto out = renderMotion(*module, 120, notesOnAtStart({60, 64, 67}));
    const int from = 8192, to = out.getNumSamples();
    const auto band = [&](double hz) {
        double p = 0.0;
        for (double f = hz - 10.0; f <= hz + 10.0; f += 2.0)
            p += powerAt(out, f, from, to);
        return p;
    };
    const double c = band(440.0), e = band(440.0 * std::pow(2.0, 4.0 / 12.0));
    const double g = band(440.0 * std::pow(2.0, 7.0 / 12.0)), between = band(497.0);
    for (const double p : {c, e, g})
        EXPECT_GT(p, 10.0 * between) << "each held note is its own cloud at its own pitch: " << c << " " << e << " "
                                     << g << " vs " << between;
    EXPECT_EQ(module->displayVoiceCount(), 3) << "the status bar counts the held chord voices";
}

TEST(SamplerGranularMotion, PitchSpreadScattersGrainPitches) {
    const auto rendered = [](float spread) {
        auto module = motionModule(sineSource(440.0f));
        setMotionParam(*module, "pitchSpread", spread);
        return renderMotion(*module, 60, notesOnAtStart({60}));
    };
    const auto plain = rendered(0.0f), spread = rendered(7.0f);
    const int from = 4096, to = plain.getNumSamples();
    const double plainRatio = powerAt(plain, 440.0, from, to) / (rmsOf(plain, 0, from, to) * rmsOf(plain, 0, from, to));
    const double spreadRatio =
        powerAt(spread, 440.0, from, to) / (rmsOf(spread, 0, from, to) * rmsOf(spread, 0, from, to));
    EXPECT_LT(spreadRatio, 0.5 * plainRatio) << "spread grains leave the note's own pitch";
}

TEST(SamplerGranularMotion, StereoSpreadDecorrelatesTheLegs) {
    const auto rendered = [](float spread) {
        auto module = motionModule(sineSource(330.0f));
        setMotionParam(*module, "stereoSpread", spread);
        return renderMotion(*module, 40, notesOnAtStart({60}));
    };
    const auto centred = rendered(0.0f);
    for (int i = 0; i < centred.getNumSamples(); ++i)
        ASSERT_EQ(centred.getSample(0, i), centred.getSample(1, i)) << "no spread: both legs exactly equal";

    const auto wide = rendered(1.0f);
    double diff = 0.0, sum = 0.0;
    for (int i = 4096; i < wide.getNumSamples(); ++i) {
        const double l = wide.getSample(0, i), r = wide.getSample(1, i);
        diff += (l - r) * (l - r);
        sum += (l + r) * (l + r);
    }
    EXPECT_GT(diff, 0.05 * sum) << "spread grains pan apart";
    EXPECT_NEAR(rmsOf(wide, 0, 4096, wide.getNumSamples()), rmsOf(centred, 0, 4096, centred.getNumSamples()),
                0.35 * rmsOf(centred, 0, 4096, centred.getNumSamples()))
        << "constant power: a wide cloud is about as loud";
}

// The source is a ramp, so a grain's level says where it reads.
TEST(SamplerGranularMotion, ScanZeroHoldsTheReadPositionAndScanMovesIt) {
    const auto ramp = sampler_test::makeSample(88200, 1, kMotionRate, [](int, int i) { return (float)i / 88200.0f; });
    auto held = motionModule(ramp);
    setMotionParam(*held, "start", 0.2f);
    renderMotion(*held, 40, notesOnAtStart({60}));
    EXPECT_FLOAT_EQ(held->getPlayheadPosition(), 0.2f) << "scan 0: the cloud stays on Start";

    auto scanned = motionModule(ramp);
    setMotionParam(*scanned, "start", 0.2f);
    setMotionParam(*scanned, "scan", 100.0f);
    const auto out = renderMotion(*scanned, 40, notesOnAtStart({60}));
    const float moved = scanned->getPlayheadPosition();
    // 40 blocks at the recorded speed is 20480 frames of an 88200-frame file.
    EXPECT_NEAR(moved, 0.2f + 20480.0f / 88199.0f, 0.01f) << "scan 100 %: the centre moves at the recorded speed";
    EXPECT_GT(rmsOf(out, 0, 18000, 20480), rmsOf(out, 0, 2048, 4096) * 1.3) << "later grains read further on";

    // Sweeping back to 0 holds wherever the scan got to.
    setMotionParam(*scanned, "scan", 0.0f);
    renderMotion(*scanned, 10, {});
    EXPECT_FLOAT_EQ(scanned->getPlayheadPosition(), moved);

    // A new note starts the scan again from Start.
    renderMotion(*scanned, 2, [](int b, juce::MidiBuffer& m) {
        if (b == 0) {
            m.addEvent(juce::MidiMessage::noteOff(1, 60), 0);
            m.addEvent(juce::MidiMessage::noteOn(1, 62, 1.0f), 1);
        }
    });
    EXPECT_FLOAT_EQ(scanned->getPlayheadPosition(), 0.2f);
}

TEST(SamplerGranularMotion, ScanWrapsInsideTheRegion) {
    auto module = motionModule(sineSource(220.0f));
    setMotionParam(*module, "start", 0.5f);
    setMotionParam(*module, "scan", -200.0f);
    for (int k = 0; k < 20; ++k) {
        renderMotion(*module, 10, k == 0 ? notesOnAtStart({60}) : MidiAt{});
        const float p = module->getPlayheadPosition();
        ASSERT_GE(p, 0.5f - 1.0e-4f) << "a reverse scan wraps back to End, never below Start";
        ASSERT_LE(p, 1.0f);
    }
}

TEST(SamplerGranularMotion, GrainShapesDifferAtComparableLoudness) {
    const auto rendered = [](int shape) {
        auto module = motionModule(sineSource(440.0f));
        setMotionParam(*module, "grainShape", (float)shape);
        return renderMotion(*module, 40, notesOnAtStart({60}));
    };
    const auto hann = rendered(0);
    const double hannRms = rmsOf(hann, 0, 4096, hann.getNumSamples());
    for (const int shape : {1, 2}) {
        const auto other = rendered(shape);
        float d = 0.0f;
        for (int i = 0; i < hann.getNumSamples(); ++i)
            d = std::max(d, std::abs(other.getSample(0, i) - hann.getSample(0, i)));
        EXPECT_GT(d, 0.01f) << "shape " << shape << " sounds different";
        EXPECT_NEAR(rmsOf(other, 0, 4096, other.getNumSamples()), hannRms, 0.25 * hannRms)
            << "shape " << shape << " keeps Hann's loudness";
    }
}

TEST(SamplerGranularMotion, EveryShapeIsZeroAtBothEndsAndMatchesHannsEnergy) {
    using synth::sampler::GrainShape;
    for (const auto shape : {GrainShape::Hann, GrainShape::Smooth, GrainShape::Sharp}) {
        EXPECT_NEAR(synth::sampler::grainWindow(shape, 0.0f), 0.0f, 1.0e-6f);
        EXPECT_NEAR(synth::sampler::grainWindow(shape, 1.0f), 0.0f, 1.0e-6f);
        double meanSquare = 0.0;
        constexpr int n = 20000;
        for (int i = 0; i < n; ++i) {
            const float w = synth::sampler::grainWindow(shape, ((float)i + 0.5f) / (float)n);
            meanSquare += (double)w * w / n;
        }
        EXPECT_NEAR(meanSquare, 0.375, 0.002) << "shape " << (int)shape;
    }
}

TEST(SamplerGranularMotion, ChordNoteOffFadesItsVoiceOut) {
    auto module = motionModule(sineSource(440.0f));
    const auto out = renderMotion(*module, 24, [](int b, juce::MidiBuffer& m) {
        if (b == 0)
            for (const int n : {60, 64, 67})
                m.addEvent(juce::MidiMessage::noteOn(1, n, 1.0f), 0);
        if (b == 16)
            for (const int n : {60, 64, 67})
                m.addEvent(juce::MidiMessage::noteOff(1, n), 100);
    });
    const int off = 16 * kMotionBlock + 100;
    EXPECT_GT(rmsOf(out, 0, off, off + 32), 1.0e-3) << "the voices fade rather than stop";
    EXPECT_LT(maxStep(out, 0, off - 64, off + 64), 1.5f * maxStep(out, 0, off - 2048, off - 64)) << "no click";
    EXPECT_EQ(rmsOf(out, 0, off + 1326, out.getNumSamples()), 0.0) << "silent once every voice has faded";
    EXPECT_FALSE(module->isPlaying());
}

TEST(SamplerGranularMotion, ANinthNoteStealsTheOldestWithoutAClick) {
    auto module = motionModule(sineSource(440.0f));
    const auto out = renderMotion(*module, 30, [](int b, juce::MidiBuffer& m) {
        if (b < 9)
            m.addEvent(juce::MidiMessage::noteOn(1, 48 + 2 * b, 1.0f), 10);
    });
    EXPECT_EQ(module->displayVoiceCount(), 8) << "eight clouds at most";
    const int steal = 8 * kMotionBlock + 10;
    EXPECT_LT(maxStep(out, 0, steal - 32, steal + 128), 1.5f * maxStep(out, 0, 6 * kMotionBlock, steal - 32));
    for (int i = 0; i < out.getNumSamples(); ++i)
        ASSERT_LE(std::abs(out.getSample(0, i)), 1.0f);
}

// One held note on the chord path renders what the single cloud renders (the same grains, the same 24-grain limit:
// density 100 with 500 ms grains runs the pool out), up to rounding.
TEST(SamplerGranularMotion, OneChordVoiceMatchesTheSingleCloud) {
    const auto rendered = [](bool chords) {
        auto module = motionModule(sineSource(440.0f));
        setMotionParam(*module, "chords", chords ? 1.0f : 0.0f);
        setMotionParam(*module, "density", 100.0f);
        setMotionParam(*module, "grainSize", 500.0f);
        return renderMotion(*module, 40, notesOnAtStart({64}));
    };
    const auto mono = rendered(false), chord = rendered(true);
    ASSERT_GT(rmsOf(mono, 0, 0, mono.getNumSamples()), 0.01);
    for (int ch = 0; ch < 2; ++ch)
        for (int i = 0; i < mono.getNumSamples(); ++i)
            ASSERT_NEAR(chord.getSample(ch, i), mono.getSample(ch, i), 1.0e-5f) << "ch " << ch << " at " << i;
}

TEST(SamplerGranularMotion, SwitchingChordsMidNoteDoesNotClick) {
    auto module = motionModule(sineSource(440.0f));
    juce::AudioParameterBool* chords =
        dynamic_cast<juce::AudioParameterBool*>(findParameterByID(module.get(), "chords"));
    const auto out = renderMotion(*module, 40, notesOnAtStart({60, 67}), [&](int b) {
        if (b == 12)
            *chords = false;
        if (b == 24)
            *chords = true;
    });
    const float steady = maxStep(out, 0, 4096, 12 * kMotionBlock);
    for (const int at : {12, 24})
        EXPECT_LT(maxStep(out, 0, at * kMotionBlock - 8, at * kMotionBlock + 256), 1.5f * steady) << "block " << at;
    EXPECT_GT(rmsOf(out, 0, 13 * kMotionBlock, 23 * kMotionBlock), 0.01) << "chords off: the single cloud plays";
}

TEST(SamplerGranularMotion, ATriggerCableKeepsTheSingleCloud) {
    auto module = motionModule(sineSource(440.0f));
    juce::AudioBuffer<float> block(SamplerModule::kNumChannels, kMotionBlock);
    for (int b = 0; b < 4; ++b) {
        block.clear();
        juce::FloatVectorOperations::fill(block.getWritePointer(SamplerModule::kTriggerCh), 1.0f, kMotionBlock);
        juce::MidiBuffer midi;
        if (b == 0)
            for (const int n : {60, 64, 67})
                midi.addEvent(juce::MidiMessage::noteOn(1, n, 1.0f), 0);
        module->processBlock(block, midi);
    }
    EXPECT_EQ(module->displayVoiceCount(), 1) << "a trigger cable plays one cloud";
}

TEST(SamplerGranularMotion, NewParametersAreAppendedAfterMono) {
    SamplerModule module;
    juce::StringArray ids;
    for (auto* p : module.getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p))
            ids.add(withId->paramID);
    const int mono = ids.indexOf("mono");
    ASSERT_GE(mono, 0);
    EXPECT_EQ(ids.indexOf("pitchSpread"), mono + 1);
    EXPECT_EQ(ids.indexOf("stereoSpread"), mono + 2);
    EXPECT_EQ(ids.indexOf("scan"), mono + 3);
    EXPECT_EQ(ids.indexOf("grainShape"), mono + 4);
    EXPECT_EQ(ids.indexOf("chords"), mono + 5);
    EXPECT_EQ(module.getInputPortLabel(SamplerModule::kPitchSpreadCVCh), "Pitch Spread");
    EXPECT_EQ(module.getInputPortLabel(SamplerModule::kStereoSpreadCVCh), "Stereo Spread");
    EXPECT_EQ(module.getInputPortLabel(SamplerModule::kScanCVCh), "Scan");
    EXPECT_EQ(findParameterByID(&module, "scan")->getText(findParameterByID(&module, "scan")->getValue(), 32), "0 %");
}

TEST(SamplerGranularMotion, ScanCvMovesTheReadCentre) {
    auto module = motionModule(sineSource(220.0f));
    setMotionParam(*module, "start", 0.1f);
    juce::AudioBuffer<float> block(SamplerModule::kNumChannels, kMotionBlock);
    for (int b = 0; b < 20; ++b) {
        block.clear();
        juce::FloatVectorOperations::fill(block.getWritePointer(SamplerModule::kScanCVCh), 0.25f, kMotionBlock);
        juce::MidiBuffer midi;
        if (b == 0)
            midi.addEvent(juce::MidiMessage::noteOn(1, 60, 1.0f), 0);
        module->processBlock(block, midi);
    }
    EXPECT_GT(module->getPlayheadPosition(), 0.15f) << "a quarter of the knob's span is +100 %";
}
