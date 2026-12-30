// PitchKeyRenderTests.cpp -- what the Song key switch does to the sound of the Oscillator, the Wavetable and the
// Sampler. A movement that lands on a note must render exactly what a cable moving straight to that note renders with
// the switch off, so each case compares two renders instead of guessing a pitch.
#include "../../TestAudioHelpers.h"
#include "../Sampler/SamplerTestWavs.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/PitchKey/PitchKeySwitch.h"
#include "Modules/Sampler/SamplerChordVoices.h"
#include "Modules/SamplerModule.h"
#include "Music/SongKey.h"
#include "Transport/TransportService.h"
#include <gtest/gtest.h>
#include <set>

namespace {

constexpr double kRate = 44100.0;
constexpr int kBlock = 256;
namespace ids = synth::pitch_key_ids;

synth::MusicalScale dDorian() { return synth::makeScale(2, synth::scalePresetIndex("Dorian")); }

void set(ModuleBase& module, const char* id, float plain) {
    auto* p = findParameterByID(&module, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(plain));
}

int channelOf(const ModuleBase& module, const char* paramId) {
    for (const auto& target : module.getModulationTargets())
        if (const auto* param = module.parameterForModTarget(target); param != nullptr && param->paramID == paramId)
            return target.channelIndex;
    ADD_FAILURE() << "no jack for " << paramId;
    return 0;
}

struct Cable {
    const char* param;
    std::function<float(int sample)> cv;
};

Cable steady(const char* param, float cv) {
    return {param, [cv](int) { return cv; }};
}

struct Take {
    bool on = false;
    std::optional<synth::MusicalScale> songKey = dDorian();
    std::vector<int> notes{62};
    std::vector<Cable> cables;
    std::function<void(int block, synth::TransportService&, ModuleBase&)> before = nullptr;
    int blocks = 24;
};

std::vector<float> render(ModuleBase& module, const Take& take) {
    synth::TransportService transport;
    transport.setSongKey(take.songKey);
    module.setPlayHead(&transport);
    set(module, ids::kSwitch, take.on ? 1.0f : 0.0f);
    const int channels = juce::jmax(module.getTotalNumInputChannels(), module.getTotalNumOutputChannels());
    std::vector<float> out;
    for (int b = 0; b < take.blocks; ++b) {
        if (take.before)
            take.before(b, transport, module);
        juce::AudioBuffer<float> block(channels, kBlock);
        block.clear();
        for (const auto& cable : take.cables)
            for (int i = 0; i < kBlock; ++i)
                block.setSample(channelOf(module, cable.param), i, cable.cv(b * kBlock + i));
        juce::MidiBuffer midi;
        if (b == 0)
            for (const int note : take.notes)
                midi.addEvent(juce::MidiMessage::noteOn(1, note, 1.0f), 0);
        module.processBlock(block, midi);
        out.insert(out.end(), block.getReadPointer(0), block.getReadPointer(0) + kBlock);
    }
    module.setPlayHead(nullptr);
    return out;
}

float largestGap(const std::vector<float>& a, const std::vector<float>& b) {
    float gap = a.size() == b.size() ? 0.0f : 1.0e9f;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        gap = std::max(gap, std::abs(a[i] - b[i]));
    return gap;
}

float peakOf(const std::vector<float>& x) {
    float peak = 0.0f;
    for (const float v : x)
        peak = std::max(peak, std::abs(v));
    return peak;
}

std::unique_ptr<ModuleBase> made(const char* type) {
    return std::unique_ptr<ModuleBase>(&dynamic_cast<ModuleBase&>(*synth::AIStateMapper::createModule(type).release()));
}

std::unique_ptr<ModuleBase> steadyPhase(const char* type) {
    auto module = made(type);
    set(*module, "randomPhase", 0.0f);
    module->prepareToPlay(kRate, kBlock);
    return module;
}

using Maker = std::function<std::unique_ptr<ModuleBase>()>;
std::vector<Maker> tunedModules() {
    return {[] { return steadyPhase("Oscillator"); }, [] { return steadyPhase("Wavetable"); }};
}

std::unique_ptr<ModuleBase> sampler(int mode, float spread = 0.0f, bool chords = false) {
    auto module = std::make_unique<SamplerModule>();
    module->prepareToPlay(kRate, kBlock);
    module->installSample(sampler_test::makeSample(88200, 1, kRate,
                                                   [](int, int i) {
                                                       return 0.5f * std::sin(juce::MathConstants<float>::twoPi *
                                                                              220.0f * (float)i / (float)kRate);
                                                   }),
                          false);
    module->seedGrainRandom(42);
    module->setMidiInputWired(true);
    set(*module, "playMode", (float)mode);
    set(*module, "spray", 0.0f);
    set(*module, "pitchSpread", spread);
    set(*module, "chords", chords ? 1.0f : 0.0f);
    return module;
}

Cable pitchCable(float semitones) { return steady("pitch", semitones / 48.0f); } // the knob's -24..24 span

} // namespace

TEST(PitchKeyRender, OscillatorAndWavetableLandOctavePlusCoarseOnceUnrounded) {
    for (const auto& make : tunedModules()) {
        const auto expectLands = [&](int held, float octaves, float coarse, float landed) {
            Take on{true};
            on.notes = {held};
            on.cables = {steady("octave", octaves / 4.0f), steady("coarse", coarse / 12.0f)};
            Take straight;
            straight.notes = {held};
            straight.cables = {steady("coarse", landed / 12.0f)};
            const auto a = render(*make(), on), b = render(*make(), straight);
            EXPECT_GT(peakOf(a), 0.05f);
            EXPECT_EQ(largestGap(a, b), 0.0f) << make()->getName() << " " << held << " " << octaves << " " << coarse;
        };
        expectLands(62, 0.0f, 3.6f, 3.0f);   // D up 3.6: F is nearer than G
        expectLands(62, 0.0f, 3.9f, 3.0f);   // just under half way from F to G
        expectLands(62, 0.0f, 4.1f, 5.0f);   // unrounded 4.1 is nearer G; rounded first, 4 would tie down to F
        expectLands(62, -1.0f, 4.1f, -7.0f); // one landing on the sum
        expectLands(66, 0.0f, 3.4f, 3.0f);   // F# held: A
        expectLands(66, 0.0f, 0.4f, 0.0f);   // F# held stays F#
    }
}

TEST(PitchKeyRender, KnobsAndFineAreAddedAfterTheLanding) {
    for (const auto& make : tunedModules()) {
        const auto knobs = [](ModuleBase& m) {
            set(m, "coarse", 1.0f);
            set(m, "fine", 8.0f);
        };
        auto a = make(), b = make();
        knobs(*a);
        knobs(*b);
        Take on{true};
        on.cables = {steady("coarse", 4.1f / 12.0f), steady("fine", 0.13f)};
        Take straight;
        straight.cables = {steady("coarse", 5.0f / 12.0f), steady("fine", 0.13f)};
        EXPECT_EQ(largestGap(render(*a, on), render(*b, straight)), 0.0f) << a->getName();
    }
}

TEST(PitchKeyRender, AutomatingAKnobIsByHand) {
    const auto sweep = [](int block, synth::TransportService&, ModuleBase& m) {
        set(m, dynamic_cast<SamplerModule*>(&m) != nullptr ? "pitch" : "coarse", (float)(block % 7) - 3.0f);
    };
    auto makers = tunedModules();
    for (int mode = 0; mode < 2; ++mode)
        makers.push_back([mode] { return sampler(mode); });
    for (const auto& make : makers) {
        Take on{true}, off;
        on.before = off.before = sweep;
        EXPECT_EQ(largestGap(render(*make(), on), render(*make(), off)), 0.0f) << make()->getName();
        const bool isSampler = dynamic_cast<SamplerModule*>(make().get()) != nullptr;
        on.cables = {isSampler ? pitchCable(3.4f) : steady("coarse", 3.4f / 12.0f)};
        off.cables = {isSampler ? pitchCable(3.0f) : steady("coarse", 3.0f / 12.0f)};
        EXPECT_LT(largestGap(render(*make(), on), render(*make(), off)), 2.0e-3f)
            << make()->getName() << ": the cable lands, the moving knob is added to it";
    }
}

TEST(PitchKeyRender, WithNoSongKeyOnSoundsExactlyLikeOff) {
    auto makers = tunedModules();
    makers.push_back([] { return sampler(SamplerModule::kModeSample); });
    makers.push_back([] { return sampler(SamplerModule::kModeGranular, 7.0f); });
    makers.push_back([] { return sampler(SamplerModule::kModeGranular, 7.0f, true); });
    for (const auto& make : makers) {
        Take on{true}, off;
        on.songKey = off.songKey = std::nullopt;
        const bool isSampler = dynamic_cast<SamplerModule*>(make().get()) != nullptr;
        on.cables = off.cables = {steady(isSampler ? "pitch" : "coarse", 0.11f)};
        EXPECT_EQ(largestGap(render(*make(), on), render(*make(), off)), 0.0f) << make()->getName();
    }
}

TEST(PitchKeyRender, TheSamplerLandsInEveryModeFromItsOwnHeldNotes) {
    const auto expectLands = [](const Maker& make, std::vector<int> notes, float moved, float landed) {
        Take on{true}, straight;
        on.notes = straight.notes = notes;
        on.cables = {pitchCable(moved)};
        straight.cables = {pitchCable(landed)};
        const auto a = render(*make(), on), b = render(*make(), straight);
        EXPECT_GT(peakOf(a), 0.02f);
        EXPECT_LT(largestGap(a, b), 2.0e-3f) << notes[0] << " " << moved;
    };
    for (const bool chords : {false, true}) {
        const Maker granular = [chords] { return sampler(SamplerModule::kModeGranular, 0.0f, chords); };
        expectLands(granular, {62}, 3.9f, 3.0f);
        expectLands(granular, {66}, 3.4f, 3.0f);
    }
    expectLands([] { return sampler(SamplerModule::kModeSample); }, {62}, 3.9f, 3.0f);
    expectLands([] { return sampler(SamplerModule::kModeSample); }, {66}, -0.4f, 0.0f);

    const Maker instrument = [] {
        auto module = sampler(SamplerModule::kModeSample);
        static sampler_test::TempDir dir;
        const auto wav = dir.file("sine.wav"), sfz = dir.file("sine.sfz");
        if (!sfz.existsAsFile()) {
            sampler_test::writeWav(wav, 88200, 1, kRate, [](int, int i) { return 0.5f * std::sin(0.06f * (float)i); });
            sfz.replaceWithText("<region> sample=sine.wav lokey=0 hikey=127 pitch_keycenter=60\n");
        }
        EXPECT_TRUE(static_cast<SamplerModule&>(*module).loadInstrumentFromSfz(sfz));
        return module;
    };
    expectLands(instrument, {62}, 3.9f, 3.0f);
    expectLands(instrument, {66}, 3.4f, 3.0f);
}

// Two held notes and one cable: D up 4.1 goes to G (5), F# up 4.1 to A# out of the key, so to A or B by distance.
// Unison copies are detuned round the landed pitch, and Note Glide slides to it.
TEST(PitchKeyRender, TheSamplersUnisonAndGlideSitOnTheLandedPitch) {
    const auto play = [](bool on, float moved) {
        auto module = sampler(0);
        set(*module, "unison", 3.0f);
        set(*module, "detune", 20.0f);
        set(*module, "sampleGlide", 60.0f);
        Take take{on};
        take.cables = {pitchCable(moved)};
        return render(*module, take);
    };
    const auto landed = play(true, 3.4f); // D up 3.4 st lands on F, 3 st
    EXPECT_GT(peakOf(landed), 0.05f);
    EXPECT_LT(largestGap(landed, play(false, 3.0f)), 1.0e-3f);
    EXPECT_GT(largestGap(landed, play(false, 3.4f)), 1.0e-2f);
}

TEST(PitchKeyRender, EveryChordNoteLandsByItself) {
    synth::sampler::ChordVoices voices;
    const auto key = synth::PitchKey{true, 2, dDorian().mask};
    EXPECT_EQ(synth::snapPitchMovement(62, 4.1f, key), 5.0f);
    EXPECT_EQ(synth::snapPitchMovement(65, 4.1f, key), 4.0f);
    Take together{true}, first{true}, second{true};
    together.cables = first.cables = second.cables = {pitchCable(4.1f)};
    together.notes = {62, 65};
    first.notes = {62};
    second.notes = {65};
    const auto make = [] { return sampler(SamplerModule::kModeGranular, 0.0f, true); };
    const auto both = render(*make(), together), a = render(*make(), first), b = render(*make(), second);
    // Two notes play at 1/sqrt(2) of one each.
    float gap = 0.0f;
    for (size_t i = 2048; i < both.size(); ++i)
        gap = std::max(gap, std::abs(both[i] - (a[i] + b[i]) / std::sqrt(2.0f)));
    EXPECT_LT(gap, 2.0e-3f);
}

// The cloud on its own: cable and spread are one movement, the random sequence is the switch's business in neither
// state, and Fine (in `increment`) stays out of it.
TEST(PitchKeyRender, AGrainLandsCablePlusSpreadOnceWithTheSameDraws) {
    std::vector<float> ramp(200000);
    for (size_t i = 0; i < ramp.size(); ++i)
        ramp[i] = (float)i;
    juce::Random reference(7), sprayOn(1), motionOn(7), sprayOff(1), motionOff(7);
    const synth::PitchKey key{true, 2, dDorian().mask};
    for (int grain = 0; grain < 60; ++grain) {
        const float drawn = 9.0f * (reference.nextFloat() * 2.0f - 1.0f);
        const auto speedOf = [&](bool on, juce::Random& spray, juce::Random& motion) {
            synth::sampler::GrainCloud cloud;
            synth::sampler::GrainSpawn spawn;
            spawn.regionEnd = spawn.sampleLength = spawn.regionLength = 199999.0;
            spawn.position = 0.25f;
            spawn.increment = 1.01; // Fine
            spawn.pitchSpread = 9.0f;
            spawn.heldNote = 62;
            if (on) {
                spawn.key = &key;
                spawn.cableSemis = 2.3f;
            }
            cloud.tick(spawn, 1.0f, kRate, spray, motion);
            // A Hann window sums to half its length, so the window-weighted read of a ramp gives the grain's middle.
            double weighted = 0.0;
            const int length = (int)(spawn.grainMs * 0.001 * kRate);
            for (int i = 0; i < length; ++i) {
                float l = 0.0f, r = 0.0f;
                cloud.render(ramp.data(), ramp.data(), (int)ramp.size(), 199999.0, l, r);
                weighted += (double)l;
            }
            const double centre = weighted / (0.5 * length);
            return (centre - 0.25 * 199999.0) / (0.5 * length);
        };
        const double on = speedOf(true, sprayOn, motionOn), off = speedOf(false, sprayOff, motionOff);
        const double landed = (double)synth::snapPitchMovement(62, 2.3f + drawn, key);
        EXPECT_NEAR(on, 1.01 * std::exp2(landed / 12.0), 2.0e-3) << grain;
        EXPECT_NEAR(off, 1.01 * std::exp2((double)drawn / 12.0), 2.0e-3) << grain;
    }
}

TEST(PitchKeyRender, AKeyChangeWhilePlayingIsHeardAndDoesNotClick) {
    auto makers = tunedModules();
    makers.push_back([] { return sampler(SamplerModule::kModeSample); });
    for (const auto& make : makers) {
        const bool isSampler = dynamic_cast<SamplerModule*>(make().get()) != nullptr;
        Take take{true};
        take.cables = {isSampler ? pitchCable(4.0f) : steady("coarse", 4.0f / 12.0f)};
        // F# over D: F in Dorian, F# in D major
        take.before = [](int block, synth::TransportService& transport, ModuleBase&) {
            if (block == 12)
                transport.setSongKey(synth::makeScale(2, synth::scalePresetIndex("Major")));
        };
        Take dorian{true};
        dorian.cables = take.cables;
        const auto changed = render(*make(), take), kept = render(*make(), dorian);
        const size_t at = 12 * kBlock;
        float before = 0.0f, step = 0.0f;
        for (size_t i = 0; i < at; ++i)
            before = std::max(before, std::abs(changed[i] - kept[i]));
        for (size_t i = at; i < at + 4; ++i)
            step = std::max(step, std::abs(changed[i] - changed[i - 1]));
        EXPECT_EQ(before, 0.0f);
        EXPECT_GT(largestGap(changed, kept), 0.05f) << "the next step plays in the new key";
        if (isSampler) // the waves' own edges hide a click; the Sampler reads a sine
            EXPECT_LT(step, 0.05f) << "one sine step at most";
    }
}

// A Poly MIDI cable slides to a new note over 5 ms: the movement stays one landing instead of stepping through the
// notes on the way.
TEST(PitchKeyRender, ASlideOnThePolyPitchCableIsNotTakenForHeldNotes) {
    synth::HeldPitch held;
    held.start(440.0f);
    const synth::PitchKey key{true, 2, dDorian().mask};
    std::set<float> landings;
    for (int i = 0; i <= 220; ++i)
        landings.insert(
            synth::tuneMovementInKey(0.0f, 0.3f, held.follow(440.0f * std::exp2((float)i / 440.0f), 1), key));
    EXPECT_EQ(landings.size(), 1u);
}

// The Wavetable reads its poly cable once a block: whatever the block's length, a slide across a block's edge holds
// the note it left, then the one it reached.
TEST(PitchKeyRender, TheWavetableHoldsTheNoteASlideLeavesAtAnyBlockLength) {
    for (const int length : {64, 512, 2048}) {
        SCOPED_TRACE(length);
        const auto wavetable = made("Wavetable");
        auto& module = *wavetable;
        set(module, "poly", 1.0f);
        module.prepareToPlay(kRate, length);
        const int channels = juce::jmax(module.getTotalNumInputChannels(), module.getTotalNumOutputChannels());
        const int slideFrom = 4096 - 100, slideTo = slideFrom + 220;
        std::vector<int> held;
        for (int start = 0; start < 8192; start += length) {
            juce::AudioBuffer<float> block(channels, length);
            block.clear();
            for (int i = 0; i < length; ++i) {
                const float along =
                    juce::jlimit(0.0f, 1.0f, (float)(start + i - slideFrom) / (float)(slideTo - slideFrom));
                block.setSample(0, i, 440.0f * std::exp2((-7.0f + 7.0f * along) / 12.0f));
            }
            juce::MidiBuffer midi;
            module.processBlock(block, midi);
            const int note = module.getPitchKey()->lastHeldNote();
            if (held.empty() || held.back() != note)
                held.push_back(note);
        }
        EXPECT_EQ(held, (std::vector<int>{62, 69}));
    }
}

TEST(PitchKeyRender, FixedRateHasNoKey) {
    const auto make = [] {
        auto osc = steadyPhase("Oscillator");
        set(*osc, "rateMode", 1.0f);
        set(*osc, "fixedRate", 300.0f);
        return osc;
    };
    Take on{true}, off;
    on.cables = off.cables = {steady("coarse", 4.0f / 12.0f)};
    EXPECT_EQ(largestGap(render(*make(), on), render(*make(), off)), 0.0f);
}

// A struck sound reads its pitch once, at the strike: the cable lands there, the knobs are added after.
TEST(PitchKeyRender, PluckAndMalletLandAtTheStrike) {
    for (const juce::String type : {"Pluck", "Mallet"}) {
        SCOPED_TRACE(type.toStdString());
        const auto make = [&type] {
            auto processor = synth::AIStateMapper::createModule(type);
            std::unique_ptr<ModuleBase> m(dynamic_cast<ModuleBase*>(processor.release()));
            m->prepareToPlay(kRate, kBlock);
            return m;
        };
        const auto play = [&](bool on, float moved, float knob,
                              std::optional<synth::MusicalScale> songKey = dDorian()) {
            auto module = make();
            set(*module, "tune", knob);
            set(*module, "fine", 8.0f);
            Take take{on, songKey};
            take.cables = {steady("tune", moved / 48.0f)};
            return render(*module, take);
        };
        const auto landed = play(true, 3.4f, 0.0f); // D up 3.4 st lands on F, 3 st
        EXPECT_GT(peakOf(landed), 0.02f);
        EXPECT_LT(largestGap(landed, play(false, 3.0f, 0.0f)), 1.0e-3f);
        EXPECT_GT(largestGap(landed, play(false, 3.4f, 0.0f)), 1.0e-2f);
        EXPECT_LT(largestGap(play(true, 3.4f, 1.0f), play(false, 4.0f, 0.0f)), 1.0e-3f) << "the knob is added after";
        EXPECT_EQ(play(true, 3.4f, 0.0f, std::nullopt), play(false, 3.4f, 0.0f)) << "no song key changes nothing";
    }
}

// The listening clips: a held D on the french horn, its Pitch moved at random three times a second, the same random row
// each time. Run it with --gtest_also_run_disabled_tests and AGENTSYNTH_RENDER_WAV_DIR set.
TEST(PitchKeyRender, DISABLED_WritesTheRandomHornClips) {
    const juce::String dir = juce::SystemStats::getEnvironmentVariable("AGENTSYNTH_RENDER_WAV_DIR", {});
    ASSERT_TRUE(dir.isNotEmpty());
    const auto horn = juce::File(__FILE__).getParentDirectory().getChildFile(
        "../../../assets/sound-packs/starter/french-horn/samples/french-horn_060_l.flac");
    ASSERT_TRUE(horn.existsAsFile());
    juce::Random random(5);
    std::vector<float> row(40);
    for (auto& v : row)
        v = (random.nextFloat() * 2.0f - 1.0f) * 9.6f / 48.0f;
    const auto write = [&](const char* name, bool on, float fine) {
        SamplerModule horns;
        horns.prepareToPlay(kRate, kBlock);
        ASSERT_TRUE(horns.loadSampleFile(horn));
        horns.setMidiInputWired(true);
        set(horns, "fine", fine);
        Take take{on};
        take.blocks = (int)(8.0 * kRate / kBlock);
        take.cables = {{"pitch", [&](int s) { return row[(size_t)(s / (int)(kRate / 3.0)) % row.size()]; }}};
        const auto sound = render(horns, take);
        EXPECT_GT(peakOf(sound), 0.05f);
        EXPECT_TRUE(sampler_test::writeWav(juce::File(dir).getChildFile(name), (int)sound.size(), 1, kRate,
                                           [&](int, int i) { return sound[(size_t)i]; }));
    };
    write("horn-song-key-off.wav", false, 0.0f);
    write("horn-song-key-on-d-dorian.wav", true, 0.0f);
    write("horn-song-key-on-fine-plus-8.wav", true, 8.0f);
}
