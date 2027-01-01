// Notes that move the ring: every voice plays the values of its own snapshot, whatever else owns a knob owns it for all
// voices, and a voice on the way between two snapshots sounds like one whose knobs a lane moves.
#include "../Filter/AllocationCounter.h"
#include "Modules/Snapshots/SnapshotVoices.h"
#include "SnapshotNotesRig.h"

using namespace snapshot_test;

namespace {

enum class Plays { PerVoice, FollowsRing };
constexpr auto own = Plays::PerVoice;
constexpr auto ring = Plays::FollowsRing;

/** One stored parameter of a module with voices. `context` is what makes it heard, `from` and `to` its values (0..1) on
    the two snapshots. */
struct Line {
    const char* id;
    Plays plays;
    const char* reason;
    std::vector<std::pair<const char*, float>> context = {};
    float from = 0.2f, to = 0.8f;
};

const std::vector<std::pair<const char*, float>> kUnison{{"unison", 0.4f}};
const std::vector<std::pair<const char*, float>> kSlide{{"glide", 0.3f}};
const std::vector<std::pair<const char*, float>> kCustom{{"filterType", 1.0f}};

// Every stored parameter of the modules with voices. A new one fails the sweep until it has a line here.
const std::map<juce::String, std::vector<Line>>& lines() {
    static const char* const voice = "read by each voice's own render";
    static const char* const mono = "only the one mono voice reads it";
    static const char* const oneKey = "a block lands every voice on one key";
    static const char* const oneMix = "one output stage for all voices";
    static const char* const oneShape = "the shapes are one engine with notes of its own";
    static const std::map<juce::String, std::vector<Line>> all{
        {"Noise", {{"noiseType", own, voice}, {"color", own, voice}}},
        {"VCA", {{"gain", own, voice}}},
        {"Oscillator",
         {{"waveform", own, voice, {}, 0.0f, 1.0f},
          {"octave", own, voice},
          {"coarse", own, voice},
          {"fine", own, voice},
          {"unison", own, voice, {{"detune", 0.8f}}, 0.0f, 1.0f},
          {"detune", own, voice, kUnison},
          {"pan", own, voice},
          {"pulseWidth", own, voice, {{"waveform", 0.34f}}},
          {"glide", own, voice, {}, 0.0f, 0.5f},
          {"phase", own, voice},
          {"randomPhase", own, voice, {}, 0.0f, 1.0f},
          {"blend", own, voice, kUnison},
          {"width", own, voice, {{"unison", 0.4f}, {"dualIO", 1.0f}}},
          {"glideMode", own, voice, kSlide, 0.0f, 1.0f},
          {"glideCurve", own, voice, kSlide, 0.0f, 1.0f},
          {"legato", ring, mono, kSlide, 0.0f, 1.0f},
          {"rateMode", own, voice, {}, 0.0f, 1.0f},
          {"fixedRate", own, voice, {{"rateMode", 1.0f}}},
          {"songKey", ring, oneKey, {}, 0.0f, 1.0f},
          {"followSongKey", ring, oneKey, {{"songKey", 1.0f}}, 0.0f, 1.0f},
          {"scaleRoot", ring, oneKey, {{"songKey", 1.0f}}},
          {"scale", ring, oneKey, {{"songKey", 1.0f}}},
          {"scaleNotes", ring, oneKey, {{"songKey", 1.0f}}}}},
        {"Wavetable",
         {{"table", own, voice, {{"position", 0.6f}}, 0.0f, 0.5f},
          {"position", own, voice},
          {"octave", own, voice},
          {"coarse", own, voice},
          {"fine", own, voice},
          {"unison", own, voice, {{"detune", 0.8f}}, 0.0f, 1.0f},
          {"detune", own, voice, kUnison},
          {"warp", own, voice, {{"warpAmount", 0.6f}}, 0.1f, 0.4f},
          {"warpAmount", own, voice, {{"warp", 0.1f}}},
          {"phase", own, voice},
          {"randomPhase", own, voice, {}, 0.0f, 1.0f},
          {"spread", own, voice, kUnison},
          {"width", own, voice, {{"unison", 0.4f}, {"dualIO", 1.0f}}},
          {"blend", own, voice, kUnison},
          {"stack", own, voice, kUnison, 0.0f, 0.4f},
          {"subLevel", own, voice},
          {"subOctave", own, voice, {{"subLevel", 0.8f}}, 0.0f, 1.0f},
          {"subShape", own, voice, {{"subLevel", 0.8f}}, 0.0f, 1.0f},
          {"pan", own, voice},
          {"syncMode", own, voice, {}, 0.0f, 0.67f},
          {"interpolation", own, voice, {{"position", 0.37f}}, 0.0f, 1.0f},
          {"fmAmount", own, voice},
          {"fmRatio", own, voice, {{"fmAmount", 0.6f}}},
          {"songKey", ring, oneKey, {}, 0.0f, 1.0f},
          {"followSongKey", ring, oneKey, {{"songKey", 1.0f}}, 0.0f, 1.0f},
          {"scaleRoot", ring, oneKey, {{"songKey", 1.0f}}},
          {"scale", ring, oneKey, {{"songKey", 1.0f}}},
          {"scaleNotes", ring, oneKey, {{"songKey", 1.0f}}}}},
        {"Filter",
         {{"cutoff", own, voice},
          {"resonance", own, voice},
          {"drive", own, voice},
          {"keyTrack", own, voice},
          {"filterType", ring, "a type is a whole engine, with one state for all voices", {}, 0.0f, 0.43f},
          {"resonanceMode", ring, "it goes with the type"},
          {"mix", ring, oneMix},
          {"pan", ring, oneMix},
          {"shift", ring, oneShape, kCustom},
          {"depth", ring, oneShape, kCustom},
          {"morphX", ring, oneShape, kCustom},
          {"morphY", ring, oneShape, kCustom},
          {"morphZ", ring, oneShape, kCustom},
          {"morph3d", ring, oneShape, kCustom, 0.0f, 1.0f},
          {"morph4", ring, oneShape, kCustom},
          {"morph5", ring, oneShape, kCustom},
          {"morph6", ring, oneShape, kCustom},
          {"morph4d", ring, oneShape, kCustom, 0.0f, 1.0f},
          {"morph5d", ring, oneShape, kCustom, 0.0f, 1.0f},
          {"morph6d", ring, oneShape, kCustom, 0.0f, 1.0f}}},
        {"ADSR",
         {{"attack", own, voice, {}, 0.02f, 0.1f},
          {"decay", own, voice, {{"attack", 0.0f}, {"sustain", 0.2f}}, 0.02f, 0.2f},
          {"sustain", own, voice, {{"attack", 0.0f}, {"decay", 0.02f}}},
          {"release", own, voice, {{"attack", 0.0f}, {"sustain", 0.8f}}, 0.02f, 0.2f},
          {"hold", own, voice, {{"attack", 0.0f}, {"decay", 0.02f}, {"sustain", 0.2f}}, 0.0f, 0.1f},
          {"attackCurve", own, voice, {{"attack", 0.05f}}},
          {"decayCurve", own, voice, {{"attack", 0.0f}, {"decay", 0.05f}, {"sustain", 0.2f}}},
          {"releaseCurve", own, voice, {{"attack", 0.0f}, {"release", 0.05f}, {"sustain", 0.8f}}},
          {"tempoSync", own, voice, {{"attack", 0.3f}}, 0.0f, 1.0f},
          {"attackDiv", own, voice, {{"tempoSync", 1.0f}}, 0.0f, 0.6f},
          {"holdDiv", own, voice, {{"tempoSync", 1.0f}, {"sustain", 0.2f}, {"decayDiv", 0.0f}}, 0.0f, 0.6f},
          {"decayDiv", own, voice, {{"tempoSync", 1.0f}, {"sustain", 0.2f}, {"attackDiv", 0.0f}}, 0.0f, 0.6f},
          {"releaseDiv", own, voice, {{"tempoSync", 1.0f}, {"attackDiv", 0.0f}, {"sustain", 0.8f}}, 0.0f, 0.6f},
          {"gateThreshold", own, voice},
          {"velocity", own, voice},
          {"legato", ring, mono, {}, 0.0f, 1.0f}}}};
    return all;
}

const Line* lineOf(const juce::String& type, const juce::String& id) {
    for (const auto& line : lines().at(type))
        if (id == line.id)
            return &line;
    return nullptr;
}

// Voice 1's output while it plays kNoteB: a note, a slide up an octave and back, and its release. The slide's far note
// is on the same snapshot.
std::vector<float> hearVoiceOnB(const juce::String& type, const Line& line, bool differ) {
    PolyPlayer player(type);
    for (const auto& [id, value] : line.context)
        player.set(id, value);
    player.set(line.id, line.from);
    player.storePair([&](ModuleSnapshot&, ModuleSnapshot& b, const auto& params) {
        for (size_t p = 0; differ && p < params.size(); ++p)
            if (params[p]->paramID == line.id)
                b.values[p] = line.to;
    });
    player.notesByHand();
    auto perNote = player.snapshots().perNote();
    perNote.keys[kNoteB + 12] = 1;
    player.snapshots().setPerNote(perNote);
    if (type == "Wavetable")
        player.toneChannel = 8 + 15 - 1; // Sync
    player.prepare();
    std::vector<float> heard;
    for (int k = 0; k < 120; ++k) {
        player.notes[1] = k >= 80 ? 0 : (k >= 20 && k < 40 ? kNoteB + 12 : kNoteB);
        player.block();
        const float* out = player.out(type == "VCA" ? 0 : 1);
        heard.insert(heard.end(), out, out + kBlock);
    }
    return heard;
}

float largestDifference(const float* a, const float* b, int n) {
    float largest = 0.0f;
    for (int i = 0; i < n; ++i)
        largest = juce::jmax(largest, std::abs(a[i] - b[i]));
    return largest;
}

// Far apart in everything a voice has of its own, bar the switches that would silence the others.
void farApart(const juce::String& type, ModuleSnapshot& a, ModuleSnapshot& b,
              const std::vector<juce::RangedAudioParameter*>& params) {
    const juce::StringArray left{"randomPhase", "rateMode", "tempoSync", "gateThreshold", "syncMode", "glide"};
    for (size_t p = 0; p < params.size(); ++p) {
        const auto& id = params[p]->paramID;
        if (lineOf(type, id)->plays == ring || left.contains(id))
            continue;
        const bool stage = type == "ADSR" && id != "sustain" && id != "velocity";
        a.values[p] = stage ? 0.01f : 0.2f;
        b.values[p] = stage ? 0.05f : 0.8f;
    }
}

} // namespace

TEST(SnapshotNotesTest, EveryStoredParameterHasALine) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        PolyPlayer player(type);
        juce::StringArray stored, listed;
        for (const auto* p : player.snapshots().params())
            stored.add(p->paramID);
        for (const auto& line : lines().at(type)) {
            listed.add(line.id);
            EXPECT_TRUE(juce::String(line.reason).isNotEmpty()) << line.id;
        }
        for (const auto& id : stored)
            EXPECT_TRUE(listed.contains(id)) << "decide whether each voice has its own " << id << " and add its line";
        for (const auto& id : listed)
            EXPECT_TRUE(stored.contains(id)) << id << " is not stored any more";
        PolyPlayer mono(type);
        mono.set("poly", 0.0f);
        EXPECT_FALSE(mono.snapshots().canPlayPerNote());
        EXPECT_TRUE(player.snapshots().canPlayPerNote());
    }
}

// The ring is on A and the note on B, which differ in one parameter: a parameter of each voice is heard, one that
// follows the ring is not.
TEST(SnapshotNotesTest, AVoiceHearsExactlyTheParametersThatAreItsOwn) {
    for (const auto& [type, rows] : lines())
        for (const auto& line : rows) {
            SCOPED_TRACE(type + " " + line.id);
            const auto same = hearVoiceOnB(type, line, false), other = hearVoiceOnB(type, line, true);
            const float difference = largestDifference(same.data(), other.data(), (int)same.size());
            if (line.plays == own)
                EXPECT_GT(difference, 1.0e-3f);
            else
                EXPECT_LT(difference, 1.0e-4f) << "a ring on A still hears about a ten-thousandth of B";
        }
}

// Two notes on two snapshots at once: each voice is, sample for sample, the voice of a module that rests there.
TEST(SnapshotNotesTest, EachVoiceSoundsLikeAModuleHeldOnItsSnapshot) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        PolyPlayer notes(type), onA(type), onB(type);
        for (auto* p : {&notes, &onA, &onB})
            p->storePair([&](auto& a, auto& b, const auto& params) { farApart(type, a, b, params); });
        notes.notesByHand();
        onB.set("snapX", 1.0f);
        for (auto* p : {&notes, &onA, &onB}) {
            p->prepare();
            for (int k = 0; k < 60;
                 ++k) { // a note before: the Wavetable slides for 5 ms from the pitch a voice last had
                p->notes = k < 4 ? std::array<int, 8>{kNoteA, kNoteB} : std::array<int, 8>{};
                p->block();
            }
        }
        float loudest = 0.0f, apart = 0.0f;
        const bool summed = type == "VCA"; // its voices share an output, so each sounds alone in turn
        for (int k = 0; k < 60; ++k) {
            for (auto* p : {&notes, &onA, &onB})
                p->notes = summed ? (k < 30 ? std::array<int, 8>{kNoteA} : std::array<int, 8>{0, kNoteB})
                                  : std::array<int, 8>{kNoteA, kNoteB};
            for (auto* p : {&notes, &onA, &onB})
                p->block();
            if (k == 0 || k == 30)
                continue; // the module's own ramps from rest
            const int first = 0, second = summed ? 0 : 1;
            if (!summed || k < 30)
                ASSERT_LT(largestDifference(notes.out(first), onA.out(first), kBlock), 5.0e-5f) << "block " << k;
            if (!summed || k >= 30)
                ASSERT_LT(largestDifference(notes.out(second), onB.out(second), kBlock), 5.0e-5f) << "block " << k;
            loudest = juce::jmax(loudest, largestDifference(notes.out(second), notes.out(7), kBlock));
            apart = juce::jmax(apart, largestDifference(onA.out(second), onB.out(second), kBlock));
        }
        EXPECT_GT(loudest, summed ? 0.0f : 0.05f);
        EXPECT_GT(apart, summed ? 0.03f : 0.05f);
    }
}

// A voice gliding from one snapshot to the other adds no step of its own: it is the voice of a module whose ring a lane
// takes the same way, as AMovingOrJumpingRingSoundsLikeAutomationToTheSameValues shows for the ring itself.
TEST(SnapshotNotesTest, AGlidingVoiceSoundsLikeAutomationTakingTheRingTheSameWay) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        PolyPlayer notes(type), automated(type);
        for (auto* p : {&notes, &automated})
            p->storePair([&](auto& a, auto& b, const auto& params) { farApart(type, a, b, params); });
        notes.notesByHand(0.4f);
        for (auto* p : {&notes, &automated})
            p->prepare();
        int moving = 0;
        for (int k = 0; k < 90; ++k) {
            const int note = k < 10 || k >= 60 ? kNoteA : kNoteB;
            for (auto* p : {&notes, &automated})
                p->notes = {0, note};
            notes.block();
            const auto dot = notes.snapshots().noteDots()[1];
            EXPECT_EQ(dot.note, note);
            EXPECT_EQ(dot.shape, note == kNoteA ? 0 : 1);
            EXPECT_TRUE(dot.sounding);
            automated.set("snapX", dot.position[0]);
            automated.block();
            moving += dot.position[0] > 0.01f && dot.position[0] < 0.99f ? 1 : 0;
            const int out = type == "VCA" ? 0 : 1;
            ASSERT_LT(largestDifference(notes.out(out), automated.out(out), kBlock), 1.0e-5f) << "block " << k;
        }
        EXPECT_GT(moving, 20) << "nothing glided";
    }
}

// Voices with no snapshot of their own follow the ring, so the per-voice path must be the shared one, value for value.
TEST(SnapshotNotesTest, NotesWithoutASnapshotFollowTheRing) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        PolyPlayer follow(type), off(type);
        for (auto* p : {&follow, &off})
            p->storePair([&](auto& a, auto& b, const auto& params) { farApart(type, a, b, params); });
        MorphPerNote unassigned;
        unassigned.mode = MorphPerNote::Mode::ByHand;
        unassigned.smoothness = 0.0f; // or each note would first glide onto the moving ring
        follow.snapshots().setPerNote(unassigned);
        for (auto* p : {&follow, &off}) {
            p->prepare();
            for (int k = 0; k < 4; ++k)
                p->block(); // silence first, so the shared ramps have settled on the ring when the notes start
        }
        for (int k = 0; k < 60; ++k) {
            for (auto* p : {&follow, &off}) {
                p->notes = {kNoteA, kNoteB, 0, 72};
                p->set("snapX", k < 40 ? (float)k / 40.0f : (float)((k / 5) % 2));
                p->block();
            }
            EXPECT_NE(follow.snapshots().playingVoices(), nullptr);
            EXPECT_EQ(off.snapshots().playingVoices(), nullptr);
            EXPECT_EQ(follow.snapshots().noteDots()[0].shape, -1);
            for (int ch = 0; ch < (type == "VCA" ? 1 : 4); ++ch)
                ASSERT_LT(largestDifference(follow.out(ch), off.out(ch), kBlock), 1.0e-5f)
                    << "block " << k << " channel " << ch;
        }
    }
}

// Off plays what a module without snapshots plays when they all say the same.
TEST(SnapshotNotesTest, OffIsBitIdenticalToNoSnapshots) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        PolyPlayer off(type), none(type);
        off.storePair([](auto&, auto&, const auto&) {});
        MorphPerNote stored; // Off, though the rest is set up
        stored.keys[kNoteA] = 1;
        stored.smoothness = 0.9f;
        off.snapshots().setPerNote(stored);
        for (const auto* p : off.snapshots().params()) // a snapshot keeps 0..1, so its values have been through that
            none.set(p->paramID, p->getValue());
        for (auto* p : {&off, &none})
            p->prepare();
        for (int k = 0; k < 40; ++k) {
            for (auto* p : {&off, &none}) {
                p->notes = k % 20 < 15 ? std::array<int, 8>{kNoteA, kNoteB} : std::array<int, 8>{};
                p->block();
            }
            for (int ch = 0; ch < 8; ++ch)
                ASSERT_EQ(largestDifference(off.out(ch), none.out(ch), kBlock), 0.0f) << "block " << k;
            for (const auto& dot : off.snapshots().noteDots())
                EXPECT_FALSE(dot.sounding);
        }
    }
}

// Who owns a knob owns it for every voice: a hand, then a lane, then Keep out.
TEST(SnapshotNotesTest, AHandALaneAndKeepOutWinForEveryVoice) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        const auto id = juce::String(lines().at(type).front().id);
        PolyPlayer player(type);
        player.storePair([&](auto& a, auto& b, const auto& params) { farApart(type, a, b, params); });
        player.notesByHand();
        player.prepare();
        player.notes = {kNoteA, kNoteB};
        auto& param = *findParameterByID(&player.module(), id);
        const int slot = player.snapshots().slotOf(param);
        ASSERT_GE(slot, 0);
        const auto drives = [&] {
            const auto* voices = player.snapshots().playingVoices();
            return voices != nullptr && voices->drives(slot);
        };
        player.block();
        ASSERT_TRUE(drives());
        EXPECT_NE(player.snapshots().playingVoices()->value(slot, 0),
                  player.snapshots().playingVoices()->value(slot, 1));

        param.beginChangeGesture();
        param.setValueNotifyingHost(0.5f);
        player.block();
        EXPECT_FALSE(drives()) << "a hand";
        param.endChangeGesture();
        for (int k = 0; k < 200; ++k)
            player.block();
        EXPECT_TRUE(drives()) << "the hand let go long ago";

        player.snapshots().laneStampFor(param)->store(true);
        param.setValue(0.5f);
        player.block();
        EXPECT_FALSE(drives()) << "a lane";
        player.block();
        EXPECT_TRUE(drives());

        player.snapshots().setKeptOut({id});
        player.block();
        EXPECT_FALSE(drives()) << "kept out";
    }
}

// The same through the ears: with the Level held, both voices play the held Level, and after it each its own. The turn
// went into the snapshot the ring rests on, so the first voice keeps it.
TEST(SnapshotNotesTest, AHeldLevelIsHeardOnEveryVoice) {
    synth::SnapshotBlend::setHandWaitSeconds(0.0);
    PolyPlayer vca("VCA");
    vca.storePair([](auto& a, auto& b, const auto&) {
        a.values[0] = 0.1f;
        b.values[0] = 0.7f;
    });
    vca.notesByHand();
    vca.prepare();
    vca.notes = {kNoteA, kNoteB};
    const auto level = [&](int blocks) {
        float peak = 0.0f;
        for (int k = 0; k < blocks; ++k) {
            vca.block();
            for (int i = 0; k >= blocks - 5 && i < kBlock; ++i) // a few blocks hold a whole wave
                peak = juce::jmax(peak, std::abs(vca.out(0)[i]));
        }
        return peak / 0.5f; // the sum of the voices' Levels, both playing the same tone
    };
    const float apart = level(20);
    auto& gain = *findParameterByID(&vca.module(), "gain");
    gain.beginChangeGesture();
    gain.setValueNotifyingHost(0.3f);
    const float held = level(20);
    gain.endChangeGesture();
    EXPECT_NEAR(held / 0.6f, apart / 0.8f, 0.005f);
    EXPECT_NEAR(level(200) / (0.3f + 0.7f), apart / 0.8f, 0.005f);
    synth::SnapshotBlend::setHandWaitSeconds(0.25);
}

// Random gives a repeated note of the same pitch a new snapshot, which only a gate can show.
TEST(SnapshotNotesTest, ARepeatedNoteIsSeenByItsGate) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        PolyPlayer player(type);
        player.storePair([&](auto& a, auto& b, const auto& params) { farApart(type, a, b, params); });
        MorphPerNote random;
        random.mode = MorphPerNote::Mode::Random;
        random.smoothness = 0.0f;
        player.snapshots().setPerNote(random);
        player.prepare();
        int moves = 0, last = -1;
        const bool heldPitch = inputs.gate >= 0;
        for (int repeat = 0; repeat < 6; ++repeat) {
            player.notes = {kNoteA};
            for (int k = 0; k < 4; ++k)
                player.block();
            const int shape = player.snapshots().noteDots()[0].shape;
            EXPECT_GE(shape, 0);
            moves += shape != last ? 1 : 0;
            last = shape;
            if (heldPitch) {
                player.gate = 0.0f; // the pitch stays, as Poly MIDI leaves it
                for (int k = 0; k < 4; ++k)
                    player.block();
                EXPECT_FALSE(player.snapshots().noteDots()[0].sounding);
                player.gate = 0.5f;
            } else if (inputs.audio >= 0) {
                player.notes = {};
                for (int k = 0; k < 4; ++k)
                    player.block();
            }
        }
        // Noise has neither a gate nor an audio input: a repeat at the same pitch is one long note.
        EXPECT_EQ(moves, type == "Noise" ? 1 : 6);
    }
}

// Turning it off under held notes takes the voices back to the ring in a glide, then the usual path plays.
TEST(SnapshotNotesTest, TurningItOffGlidesTheVoicesBack) {
    PolyPlayer filter("Filter"), off("Filter");
    for (auto* p : {&filter, &off})
        p->storePair([&](auto& a, auto& b, const auto& params) { farApart("Filter", a, b, params); });
    filter.notesByHand();
    for (auto* p : {&filter, &off}) {
        p->prepare();
        p->notes = {kNoteA, kNoteB};
    }
    for (int k = 0; k < 20; ++k)
        filter.block(), off.block();
    ASSERT_NE(filter.snapshots().playingVoices(), nullptr);
    filter.snapshots().setPerNote({});
    filter.block(), off.block();
    EXPECT_NE(filter.snapshots().playingVoices(), nullptr) << "still on the way back";
    for (int k = 0; k < 200; ++k)
        filter.block(), off.block();
    EXPECT_EQ(filter.snapshots().playingVoices(), nullptr);
    EXPECT_LT(largestDifference(filter.out(1), off.out(1), kBlock), 1.0e-4f);
}

// The list changes under a held note: the voice stays with its snapshot wherever it went, and follows the ring once it
// is gone.
TEST(SnapshotNotesTest, AHeldNoteStaysWithItsSnapshotWhenTheListChanges) {
    PolyPlayer noise("Noise");
    noise.storePair([](auto&, auto& b, const auto&) { b.values[1] = 0.9f; });
    noise.notesByHand();
    noise.prepare();
    noise.notes = {0, kNoteB};
    noise.block();
    ASSERT_EQ(noise.snapshots().noteDots()[1].shape, 1);
    auto list = noise.snapshots().list();
    std::swap(list[0], list[1]);
    noise.snapshots().setList(list);
    noise.block();
    EXPECT_EQ(noise.snapshots().noteDots()[1].shape, 0);
    EXPECT_FLOAT_EQ(noise.snapshots().noteDots()[1].position[0], 1.0f);
    list.push_back(list[1]);
    list.erase(list.begin());
    noise.snapshots().setList(list);
    noise.block();
    EXPECT_EQ(noise.snapshots().noteDots()[1].shape, -1);
}

TEST(SnapshotNotesTest, VoicesNeverAllocateOnTheAudioThread) {
    for (const auto& [type, inputs] : voiceInputs()) {
        SCOPED_TRACE(type);
        PolyPlayer player(type);
        player.storePair([&](auto& a, auto& b, const auto& params) { farApart(type, a, b, params); });
        player.prepare();
        for (int k = 0; k < 40; ++k) {
            MorphPerNote perNote;
            perNote.mode = (MorphPerNote::Mode)((k / 10) % MorphPerNote::kNumModes);
            if (k % 10 == 0)
                player.snapshots().setPerNote(perNote);
            player.notes = {k % 4 < 2 ? kNoteA : kNoteB, 48 + k};
            const synth::test::AllocationScope scope;
            player.block();
            EXPECT_EQ(scope.count(), 0) << "block " << k;
        }
    }
}

// A module that is muted or bypassed clears its own outputs only: a Pitch or Snap cable's buffer may be shared with
// another module that has yet to read it.
TEST(SnapshotNotesTest, AMutedOrBypassedModuleLeavesTheSnapshotInputsAlone) {
    for (const auto& [type, inputs] : voiceInputs()) {
        for (const char* state : {"muted", "bypassed"}) {
            SCOPED_TRACE(type + " " + state);
            PolyPlayer player(type);
            player.storePair([](auto&, auto&, const auto&) {});
            player.prepare();
            player.set(state, 1.0f);
            const int first = player.snapshots().channelFor(0);
            const int channels = player.module().getTotalNumInputChannels();
            juce::AudioBuffer<float> buffer(juce::jmax(first, channels), kBlock);
            juce::MidiBuffer midi;
            for (int k = 0; k < 4; ++k) {
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 0.25f, kBlock);
                player.module().processBlock(buffer, midi);
            }
            for (int ch = first; ch < channels; ++ch)
                EXPECT_EQ(buffer.getSample(ch, kBlock - 1), 0.25f) << ch;
        }
    }
}
