// SamplerUnisonTests.cpp
// Unison, Detune, Blend, Width and Note Glide in the three play modes: one copy is the Sampler as it was, the copies
// widen and detune without getting louder, a Granular set fits the pool whole or not at all, and each knob has a CV.

#include "../../TestAudioHelpers.h"
#include "Modules/Sampler/SamplerGrainCloud.h"
#include "Modules/SamplerModule.h"
#include "SamplerTestWavs.h"
#include <gtest/gtest.h>

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 512;

enum Mode { kSample = 0, kGranular = 1, kInstrument = 2 };

void setParam(SamplerModule& module, const char* id, float value) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(value));
}

float actual(SamplerModule& module, const char* id) {
    auto* p = findParameterByID(&module, id);
    return p->convertFrom0to1(p->getValue());
}

float sine(int, int i) { return 0.4f * std::sin((float)(juce::MathConstants<double>::twoPi * 261.63 * i / kRate)); }

// A Sampler in `mode` playing a looping middle C, driven by MIDI.
struct Rig {
    sampler_test::TempDir dir;
    SamplerModule module;

    explicit Rig(Mode mode) {
        module.prepareToPlay(kRate, kBlock);
        module.seedGrainRandom(3);
        module.setMidiInputWired(true);
        if (mode == kInstrument) {
            sampler_test::writeWav(dir.file("sine.wav"), 88200, 1, kRate, sine);
            dir.file("sine.sfz")
                .replaceWithText("<region> sample=sine.wav key=60 lokey=0 hikey=127 "
                                 "pitch_keycenter=60 loop_mode=loop_continuous\n");
            EXPECT_TRUE(module.loadInstrumentFromSfz(dir.file("sine.sfz")));
        } else {
            module.installSample(sampler_test::makeSample(88200, 1, kRate, sine), false);
        }
        setParam(module, "playMode", (float)mode);
        setParam(module, "spray", 0.0f);
    }

    struct Out {
        std::vector<float> left, right;
    };

    // `notes` are struck at the start of the render; `cv` holds (channel, value) pairs held for every block.
    Out render(int blocks, std::vector<int> notes = {}, const std::vector<std::pair<int, float>>& cv = {}) {
        Out out;
        for (int b = 0; b < blocks; ++b) {
            juce::AudioBuffer<float> block(SamplerModule::kNumChannels, kBlock);
            block.clear();
            for (const auto& [channel, value] : cv)
                for (int i = 0; i < kBlock; ++i)
                    block.setSample(channel, i, value);
            juce::MidiBuffer midi;
            if (b == 0)
                for (int note : notes)
                    midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
            module.processBlock(block, midi);
            out.left.insert(out.left.end(), block.getReadPointer(0), block.getReadPointer(0) + kBlock);
            out.right.insert(out.right.end(), block.getReadPointer(1), block.getReadPointer(1) + kBlock);
        }
        return out;
    }
};

double rms(const std::vector<float>& x, size_t from = 0) {
    double sum = 0.0;
    for (size_t i = from; i < x.size(); ++i)
        sum += (double)x[i] * x[i];
    return std::sqrt(sum / (double)(x.size() - from));
}

float peak(const std::vector<float>& x) {
    float p = 0.0f;
    for (float v : x)
        p = std::max(p, std::abs(v));
    return p;
}

float largestStep(const std::vector<float>& x, size_t from) {
    float p = 0.0f;
    for (size_t i = from + 1; i < x.size(); ++i)
        p = std::max(p, std::abs(x[i] - x[i - 1]));
    return p;
}

double difference(const std::vector<float>& a, const std::vector<float>& b) {
    double sum = 0.0;
    for (size_t i = 0; i < a.size(); ++i)
        sum += std::abs(a[i] - b[i]);
    return sum;
}

int crossings(const std::vector<float>& x, size_t from, size_t count) {
    int n = 0;
    for (size_t i = from + 1; i < from + count; ++i)
        n += (x[i - 1] < 0.0f && x[i] >= 0.0f) ? 1 : 0;
    return n;
}

class SamplerUnisonModes : public ::testing::TestWithParam<Mode> {};

INSTANTIATE_TEST_SUITE_P(EveryMode, SamplerUnisonModes, ::testing::Values(kSample, kGranular, kInstrument),
                         [](const auto& info) {
                             return info.param == kSample     ? "Sample"
                                    : info.param == kGranular ? "Granular"
                                                              : "Instrument";
                         });

} // namespace

TEST_P(SamplerUnisonModes, OneCopyIgnoresDetuneBlendAndWidth) {
    Rig plain(GetParam()), turned(GetParam());
    setParam(turned.module, "detune", 100.0f);
    setParam(turned.module, "blend", 0.0f);
    setParam(turned.module, "width", 0.3f);
    const auto a = plain.render(20, {60});
    const auto b = turned.render(20, {60});
    ASSERT_GT(rms(a.left), 0.01);
    EXPECT_EQ(a.left, b.left);
    EXPECT_EQ(a.right, b.right);
}

// Copies of one recording start in phase: with no detune they are the single copy, not louder.
TEST_P(SamplerUnisonModes, CopiesInPhaseSoundAsOne) {
    Rig one(GetParam()), eight(GetParam());
    for (auto* rig : {&one, &eight}) {
        setParam(rig->module, "detune", 0.0f);
        setParam(rig->module, "width", 0.0f);
        setParam(rig->module, "density", 8.0f); // 24 grains hold three sets of eight without dropping one
    }
    setParam(eight.module, "unison", 8.0f);
    const auto a = one.render(20, {60});
    const auto b = eight.render(20, {60});
    ASSERT_GT(rms(a.left), 0.01);
    EXPECT_LT(difference(a.left, b.left) / (double)a.left.size(), 2.0e-3);
}

TEST_P(SamplerUnisonModes, TheCopiesDetuneAndWidenWithoutAHiddenBoost) {
    Rig one(GetParam()), eight(GetParam()), narrow(GetParam());
    setParam(eight.module, "unison", 8.0f);
    setParam(narrow.module, "unison", 8.0f);
    setParam(narrow.module, "width", 0.0f);
    const auto a = one.render(86, {60});
    const auto b = eight.render(86, {60});
    const auto c = narrow.render(86, {60});

    EXPECT_GT(difference(a.left, b.left) / (double)a.left.size(), 5.0e-3) << "detune is heard";
    EXPECT_GT(difference(b.left, b.right) / (double)b.left.size(), 5.0e-3) << "width puts the copies apart";
    EXPECT_EQ(difference(c.left, c.right), 0.0) << "width 0 keeps a mono recording mono";
    EXPECT_LT(peak(b.left), 2.0f * peak(a.left)) << "under +6 dB";
    EXPECT_GT(rms(b.left), 0.35 * rms(a.left)) << "and not turned down either";
    EXPECT_LT(rms(b.left), 2.0 * rms(a.left));
}

TEST_P(SamplerUnisonModes, BlendSetsTheOuterCopiesAgainstTheCentre) {
    Rig centre(GetParam()), outer(GetParam());
    for (auto* rig : {&centre, &outer})
        setParam(rig->module, "unison", 5.0f);
    setParam(centre.module, "blend", 0.0f);
    setParam(outer.module, "blend", 1.0f);
    const auto a = centre.render(20, {60});
    const auto b = outer.render(20, {60});
    EXPECT_GT(difference(a.left, b.left) / (double)a.left.size(), 5.0e-3);
}

TEST_P(SamplerUnisonModes, EveryUnisonKnobHasItsOwnCv) {
    struct Case {
        int channel;
        const char* id;
        float cv, knob;
    };
    for (const auto& c : {Case{SamplerModule::kUnisonCVCh, "unison", 1.0f, 8.0f},
                          Case{SamplerModule::kDetuneCVCh, "detune", 0.4f, 75.0f},
                          Case{SamplerModule::kBlendCVCh, "blend", -0.5f, 0.25f},
                          Case{SamplerModule::kWidthCVCh, "width", -0.5f, 0.5f}}) {
        SCOPED_TRACE(c.id);
        Rig cabled(GetParam()), turned(GetParam()), neither(GetParam());
        if (juce::String(c.id) != "unison")
            for (auto* rig : {&cabled, &turned, &neither})
                setParam(rig->module, "unison", 4.0f);
        setParam(turned.module, c.id, c.knob);
        const auto a = cabled.render(20, {60}, {{c.channel, c.cv}});
        const auto b = turned.render(20, {60});
        const auto n = neither.render(20, {60});
        EXPECT_LT(difference(a.left, b.left) / (double)a.left.size(), 1.0e-4) << "the CV is the knob moved";
        EXPECT_GT(difference(a.left, n.left) / (double)a.left.size(), 1.0e-3) << "and it is heard";
    }
}

class SamplerUnisonHeldNote : public ::testing::TestWithParam<Mode> {};
INSTANTIATE_TEST_SUITE_P(Continuous, SamplerUnisonHeldNote, ::testing::Values(kSample, kInstrument));

TEST_P(SamplerUnisonHeldNote, RaisingAndLoweringUnisonNeverClicks) {
    Rig rig(GetParam());
    auto all = rig.render(20, {60});
    const float steady = largestStep(all.left, 4000);
    for (float unison : {4.0f, 1.0f, 6.0f}) {
        setParam(rig.module, "unison", unison);
        const auto next = rig.render(20);
        all.left.insert(all.left.end(), next.left.begin(), next.left.end());
    }
    EXPECT_LT(largestStep(all.left, 4000), 3.0f * steady);
}

TEST(SamplerUnisonOneShot, CopiesEndByThemselvesAndTheNoteEnds) {
    for (const Mode mode : {kSample, kInstrument}) {
        SCOPED_TRACE((int)mode);
        Rig rig(mode);
        if (mode == kSample) {
            setParam(rig.module, "loop", 0.0f);
        } else {
            sampler_test::writeWav(rig.dir.file("shot.wav"), 4410, 1, kRate, sine);
            rig.dir.file("shot.sfz").replaceWithText("<region> sample=shot.wav lokey=0 hikey=127 pitch_keycenter=60\n");
            ASSERT_TRUE(rig.module.loadInstrumentFromSfz(rig.dir.file("shot.sfz")));
        }
        setParam(rig.module, "unison", 8.0f);
        setParam(rig.module, "detune", 100.0f);
        const auto out = rig.render(220, {60}); // past the longest copy
        for (float v : out.left)
            ASSERT_TRUE(std::isfinite(v));
        EXPECT_GT(rms(out.left), 0.001);
        EXPECT_EQ(peak(std::vector<float>(out.left.end() - 2000, out.left.end())), 0.0f);
        EXPECT_LT(largestStep(out.left, 200), 0.2f);
    }
}

TEST(SamplerUnisonGrains, ASetFitsThePoolWholeOrNotAtAll) {
    synth::sampler::GrainCloud cloud;
    synth::sampler::GrainUnison copies;
    copies.count = 5;
    for (int u = 0; u < copies.count; ++u)
        copies.ratio[u] = copies.gainL[u] = copies.gainR[u] = 1.0f;
    synth::sampler::GrainSpawn spawn;
    spawn.grainMs = 500.0f;
    spawn.spray = 0.5f;
    spawn.regionEnd = spawn.sampleLength = spawn.regionLength = 40000.0;
    spawn.unison = &copies;
    juce::Random spray(1), motion(2);
    for (int i = 0; i < 4; ++i) {
        cloud.restartClock();
        cloud.tick(spawn, 20.0f, kRate, spray, motion);
    }
    EXPECT_EQ(cloud.activeCount(), 20);
    const auto seed = spray.getSeed();
    cloud.restartClock();
    cloud.tick(spawn, 20.0f, kRate, spray, motion);
    EXPECT_EQ(cloud.activeCount(), 20) << "a set of five does not fit in the four grains left";
    EXPECT_EQ(spray.getSeed(), seed) << "and draws nothing";
}

// A rich recording's partials drift apart faster than its fundamental, so a cloud must not be turned down as if the
// whole sound were still in phase.
TEST(SamplerUnisonGrains, ARichRecordingKeepsItsLevelAtAnyDetune) {
    const auto rich = [](int, int i) {
        float sum = 0.0f;
        for (int k = 1; k <= 8; ++k)
            sum += std::sin((float)(juce::MathConstants<double>::twoPi * 261.63 * k * i / kRate) + 1.7f * (float)k) /
                   (float)k;
        return 0.2f * sum;
    };
    const auto level = [&](float copies, float cents, float width) {
        Rig rig(kGranular);
        rig.module.installSample(sampler_test::makeSample(88200, 1, kRate, rich), false);
        setParam(rig.module, "spray", 0.5f); // grains read all over the file, so single grains do not beat
        setParam(rig.module, "unison", copies);
        setParam(rig.module, "detune", cents);
        setParam(rig.module, "width", width);
        const auto out = rig.render(400, {60});
        return std::sqrt(0.5 * (std::pow(rms(out.left, 20000), 2.0) + std::pow(rms(out.right, 20000), 2.0)));
    };
    for (const float width : {1.0f, 0.0f}) {
        const double one = level(1.0f, 0.0f, width);
        for (const float copies : {3.0f, 5.0f, 8.0f})
            for (const float cents : {10.0f, 25.0f, 50.0f, 100.0f}) {
                const double db = 20.0 * std::log10(level(copies, cents, width) / one);
                EXPECT_NEAR(db, 0.0, 2.0) << copies << " copies at " << cents << " cents, width " << width;
            }
    }
}

TEST(SamplerNoteGlide, SlidesBetweenNotesAndIsNotHeardAtZero) {
    Rig still(kSample), glided(kSample), zero(kSample);
    setParam(glided.module, "sampleGlide", 1000.0f);
    setParam(zero.module, "sampleGlide", 0.0f);
    for (auto* rig : {&still, &glided, &zero})
        rig->render(10, {60});
    const auto a = still.render(130, {72});
    const auto b = glided.render(130, {72});
    const auto c = zero.render(130, {72});
    EXPECT_EQ(a.left, c.left);
    EXPECT_LT(crossings(b.left, 0, 8000), crossings(a.left, 0, 8000) * 3 / 4) << "it starts near the old note";
    EXPECT_NEAR(crossings(b.left, 50000, 8000), crossings(a.left, 50000, 8000), 2) << "and lands on the new one";
}

TEST(SamplerNoteGlide, ReachesNewGrainsWithChordsOffOnly) {
    for (const bool chords : {false, true}) {
        SCOPED_TRACE(chords);
        Rig still(kGranular), glided(kGranular);
        for (auto* rig : {&still, &glided})
            setParam(rig->module, "chords", chords ? 1.0f : 0.0f);
        setParam(glided.module, "sampleGlide", 1000.0f);
        for (auto* rig : {&still, &glided})
            rig->render(10, {60});
        const auto a = still.render(60, {72});
        const auto b = glided.render(60, {72});
        if (chords)
            EXPECT_EQ(a.left, b.left);
        else
            EXPECT_GT(difference(a.left, b.left) / (double)a.left.size(), 1.0e-2);
    }
}

TEST(SamplerNoteGlide, TheGlideCvAddsTime) {
    Rig still(kSample), cabled(kSample);
    for (auto* rig : {&still, &cabled})
        rig->render(10, {60});
    const std::vector<std::pair<int, float>> cv{{SamplerModule::kNoteGlideCVCh, 0.5f}};
    const auto a = still.render(20, {72});
    const auto b = cabled.render(20, {72}, cv);
    EXPECT_LT(crossings(b.left, 0, 8000), crossings(a.left, 0, 8000) * 3 / 4);
}

// A `glide` set in Instrument mode stays unheard in Sample mode, and a state from before these knobs keeps one copy.
TEST(SamplerUnisonState, AnOlderProjectPlaysAsItDid) {
    Rig plain(kSample), withInstrumentGlide(kSample);
    setParam(withInstrumentGlide.module, "glide", 0.5f);
    for (auto* rig : {&plain, &withInstrumentGlide})
        rig->render(10, {60});
    EXPECT_EQ(plain.render(20, {72}).left, withInstrumentGlide.render(20, {72}).left);

    SamplerModule module;
    juce::MemoryBlock data;
    module.getStateInformation(data);
    auto xml = juce::AudioProcessor::getXmlFromBinary(data.getData(), (int)data.getSize());
    ASSERT_NE(xml, nullptr);
    xml->removeAttribute("unison");
    xml->removeAttribute("sampleGlide");
    juce::MemoryBlock older;
    juce::AudioProcessor::copyXmlToBinary(*xml, older);
    setParam(module, "unison", 4.0f);
    setParam(module, "sampleGlide", 200.0f);
    module.setStateInformation(older.getData(), (int)older.getSize());
    EXPECT_FLOAT_EQ(actual(module, "unison"), 1.0f);
    EXPECT_FLOAT_EQ(actual(module, "sampleGlide"), 0.0f);

    setParam(module, "unison", 4.0f);
    module.applyStoredParamDefaults({}, /*trusted=*/true);
    EXPECT_FLOAT_EQ(actual(module, "unison"), 1.0f);
}
