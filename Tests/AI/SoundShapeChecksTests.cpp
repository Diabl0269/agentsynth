// SoundShapeChecks: the shape checks the eval harness scores a response with, on hand-written
// responses (positive and negative). The worked examples in the local prompt are scored against the
// same checks in AIIntegrationServiceProjectEditTests.cpp.
#include "AI/SoundShapeChecks.h"
#include <gtest/gtest.h>

using synth::soundshape::checkAccents;
using synth::soundshape::checkAcid;
using synth::soundshape::checkFilterEnvelope;
using synth::soundshape::checkPattern;
using synth::soundshape::checkPluck;
using synth::soundshape::checkWobbleExisting;
using synth::soundshape::dropDoubledClipNotes;
using synth::soundshape::repairNotePatterns;
using synth::soundshape::repairSequencerWiring;

namespace {

juce::var parse(const juce::String& json) {
    const juce::var value = juce::JSON::parse(json);
    EXPECT_FALSE(value.isVoid()) << "test JSON did not parse: " << json;
    return value;
}

// A response with one new track whose envelope params are `envelopeParams`.
juce::var trackWithEnvelope(const juce::String& envelopeParams) {
    return parse(R"({"nodes": [], "connections": [], "timelineOps": [{"op": "addInstrumentTrack",
        "name": "Lead", "instrument": "Oscillator", "envelope": {"params": )" +
                 envelopeParams + "}}]}");
}

// Filter insert 7011 and envelope 7010 on a new track, joined by `modulation`.
juce::var acidResponse(const juce::String& filterParams, const juce::String& envelopeParams,
                       const juce::String& modulation = R"({"source": 7010, "dest": 7011, "destParam": "cutoff"})",
                       const juce::String& instrumentParams = R"({"waveform": "Saw"})") {
    return parse(
        R"({"mode": "merge", "nodes": [], "connections": [], "modulations": [)" + modulation +
        R"(], "timelineOps": [{"op": "addInstrumentTrack", "name": "Acid", "instrument": "Oscillator", "instrumentParams": )" +
        instrumentParams + R"(,
        "inserts": [{"type": "Filter", "id": 7011, "params": )" +
        filterParams + R"(}], "envelope": {"id": 7010, "params": )" + envelopeParams + "}}]}");
}

const char* kExistingPatch = R"({"nodes": [{"id": 1003, "type": "Filter", "params": {"cutoff": 2000}},
    {"id": 1004, "type": "ADSR", "params": {"attack": 0.01}}, {"id": 1005, "type": "LFO"}], "connections": []})";

} // namespace

// -- checkPluck -----------------------------------------------------------------------------------

TEST(SoundShapeChecksTest, PluckPassesForAShortSustainlessTrackEnvelope) {
    const auto check =
        checkPluck(trackWithEnvelope(R"({"attack": 0.005, "decay": 0.2, "sustain": 0, "release": 0.15})"));
    EXPECT_TRUE(check.pass) << check.reason;
}

TEST(SoundShapeChecksTest, PluckFailsForASustainingDecayingOrSlowEnvelope) {
    EXPECT_FALSE(checkPluck(trackWithEnvelope(R"({"attack": 0.005, "decay": 0.2, "sustain": 0.6})")).pass);
    EXPECT_FALSE(checkPluck(trackWithEnvelope(R"({"decay": 1.2, "sustain": 0})")).pass) << "decay too long";
    EXPECT_FALSE(checkPluck(trackWithEnvelope(R"({"attack": 0.4, "decay": 0.2, "sustain": 0})")).pass)
        << "attack too slow";
    const auto check = checkPluck(trackWithEnvelope(R"({"decay": 0.2})"));
    EXPECT_FALSE(check.pass) << "a left-out sustain stands at the module default (1), which is not plucky";
    EXPECT_TRUE(check.reason.contains("not plucky")) << check.reason;
}

TEST(SoundShapeChecksTest, PluckFailsWithNoEnvelopeAtAll) {
    EXPECT_FALSE(checkPluck(parse(R"({"nodes": [{"id": 1, "type": "Oscillator"}], "connections": []})")).pass);
    const auto sampler = checkPluck(parse(R"({"timelineOps": [{"op": "addInstrumentTrack", "name": "Keys",
        "instrument": "Sampler"}]})"));
    EXPECT_FALSE(sampler.pass) << "a Sampler track has no envelope to shape";
}

TEST(SoundShapeChecksTest, PluckAcceptsAPatchAdsrNodeToo) {
    EXPECT_TRUE(checkPluck(parse(R"({"nodes": [{"id": 5, "type": "Amp Env",
        "params": {"attack": 0.01, "decay": 0.15, "sustain": 0.0, "release": 0.1}}], "connections": []})"))
                    .pass);
    EXPECT_FALSE(checkPluck(parse(R"({"nodes": [{"id": 5, "type": "ADSR", "params": {"sustain": 0.8}}],
        "connections": []})"))
                     .pass);
}

// -- checkFilterEnvelope ----------------------------------------------------------------------------

TEST(SoundShapeChecksTest, FilterEnvelopePassesForATrackEnvelopeOntoAnInsertFilterCutoff) {
    const auto check = checkFilterEnvelope(acidResponse(R"({"cutoff": 400})", R"({"decay": 0.2})"));
    EXPECT_TRUE(check.pass) << check.reason;
}

TEST(SoundShapeChecksTest, FilterEnvelopePassesForAnExistingAdsrOntoAnExistingFilterByNameOrPort) {
    const auto existing = parse(kExistingPatch);
    EXPECT_TRUE(checkFilterEnvelope(parse(R"({"mode": "merge", "nodes": [], "connections": [],
        "modulations": [{"source": 1004, "dest": 1003, "destParam": "cutoff", "amount": 0.6}]})"),
                                    existing)
                    .pass);
    // Port 1 is the Filter's cutoff input; any other port is some other parameter.
    EXPECT_TRUE(
        checkFilterEnvelope(parse(R"({"modulations": [{"source": 1004, "dest": 1003, "destPort": 1}]})"), existing)
            .pass);
    EXPECT_FALSE(
        checkFilterEnvelope(parse(R"({"modulations": [{"source": 1004, "dest": 1003, "destPort": 2}]})"), existing)
            .pass);
}

TEST(SoundShapeChecksTest, FilterEnvelopePassesForAnAdsrNodeAndFilterNodeOfTheResponse) {
    EXPECT_TRUE(checkFilterEnvelope(parse(R"({"nodes": [{"id": 1, "type": "Filter Env"}, {"id": 2, "type": "Filter"}],
        "connections": [], "modulations": [{"source": 1, "dest": 2, "destParam": "cutoff"}]})"))
                    .pass);
}

// Asked for "a bass track with a filter envelope" in a project that
// already had a track, the model routed the OTHER track's ADSR onto the new track's Filter. That
// envelope is triggered by the other track's notes, so the bass filter never moves on its own notes.
TEST(SoundShapeChecksTest, FilterEnvelopeFailsWhenANewTracksFilterIsMovedByAnotherTracksEnvelope) {
    const juce::var otherTrack = parse(R"({"nodes": [{"id": 55, "type": "ADSR", "params": {"sustain": 0}}]})");
    const auto check = checkFilterEnvelope(acidResponse(R"({"cutoff": 400})", R"({"decay": 0.2})",
                                                        R"({"source": 55, "dest": 7011, "destParam": "cutoff"})"),
                                           otherTrack);
    EXPECT_FALSE(check.pass);
    EXPECT_TRUE(check.reason.contains("track's own")) << check.reason;
}

TEST(SoundShapeChecksTest, FilterEnvelopeFailsWhenTheModulationIsNotEnvelopeToFilterCutoff) {
    const auto existing = parse(kExistingPatch);
    // No modulation at all.
    EXPECT_FALSE(checkFilterEnvelope(parse(R"({"nodes": [], "connections": []})"), existing).pass);
    // An LFO is not an envelope.
    const auto lfo = checkFilterEnvelope(parse(R"({"modulations": [{"source": 1005, "dest": 1003,
        "destParam": "cutoff"}]})"),
                                         existing);
    EXPECT_FALSE(lfo.pass);
    EXPECT_TRUE(lfo.reason.contains("not an envelope")) << lfo.reason;
    // An envelope onto something other than a Filter.
    EXPECT_FALSE(checkFilterEnvelope(parse(R"({"nodes": [{"id": 9, "type": "VCA"}],
        "modulations": [{"source": 1004, "dest": 9, "destParam": "gain"}]})"),
                                     existing)
                     .pass);
    // An envelope onto a Filter parameter other than cutoff.
    const auto resonance = checkFilterEnvelope(
        parse(R"({"modulations": [{"source": 1004, "dest": 1003, "destParam": "resonance"}]})"), existing);
    EXPECT_FALSE(resonance.pass);
    EXPECT_TRUE(resonance.reason.contains("other than cutoff")) << resonance.reason;
    // An id nothing in the response or the patch names.
    EXPECT_FALSE(
        checkFilterEnvelope(parse(R"({"modulations": [{"source": 8, "dest": 1003, "destParam": "cutoff"}]})"), existing)
            .pass);
}

// -- checkAcid --------------------------------------------------------------------------------------

TEST(SoundShapeChecksTest, AcidPassesForTheLowPassWithHighResonanceAndAShortSustainlessEnvelope) {
    const auto check = checkAcid(acidResponse(R"({"filterType": "LPF24", "cutoff": 400, "resonance": 0.8})",
                                              R"({"decay": 0.25, "sustain": 0.1})"));
    EXPECT_TRUE(check.pass) << check.reason;
    // The Filter's default type IS the 24 dB low-pass, so leaving filterType out is fine.
    EXPECT_TRUE(checkAcid(acidResponse(R"({"resonance": 0.7})", R"({"sustain": 0})")).pass);
}

TEST(SoundShapeChecksTest, AcidFailsOnTheWrongFilterTypeLowResonanceOrASustainingEnvelope) {
    const auto wrongType =
        checkAcid(acidResponse(R"({"filterType": "HPF24", "resonance": 0.8})", R"({"sustain": 0.1})"));
    EXPECT_FALSE(wrongType.pass);
    EXPECT_TRUE(wrongType.reason.contains("24 dB low-pass")) << wrongType.reason;
    EXPECT_FALSE(checkAcid(acidResponse(R"({"filterType": "LPF12", "resonance": 0.8})", R"({"sustain": 0.1})")).pass);

    const auto lowResonance = checkAcid(acidResponse(R"({"resonance": 0.3})", R"({"sustain": 0.1})"));
    EXPECT_FALSE(lowResonance.pass);
    EXPECT_TRUE(lowResonance.reason.contains("resonance")) << lowResonance.reason;
    EXPECT_FALSE(checkAcid(acidResponse(R"({})", R"({"sustain": 0.1})")).pass) << "the default resonance (0.1) is low";

    const auto sustaining = checkAcid(acidResponse(R"({"resonance": 0.8})", R"({"sustain": 0.7})"));
    EXPECT_FALSE(sustaining.pass);
    EXPECT_TRUE(sustaining.reason.contains("sustain")) << sustaining.reason;
    EXPECT_FALSE(checkAcid(acidResponse(R"({"resonance": 0.8})", R"({})")).pass) << "the default sustain is 1";
}

TEST(SoundShapeChecksTest, AcidFailsWithoutAnEnvelopeOnTheCutoff) {
    const auto onResonance = checkAcid(acidResponse(R"({"resonance": 0.8})", R"({"sustain": 0})",
                                                    R"({"source": 7010, "dest": 7011, "destParam": "resonance"})"));
    EXPECT_FALSE(onResonance.pass);
    EXPECT_FALSE(checkAcid(parse(R"({"nodes": [], "connections": []})")).pass);
}

TEST(SoundShapeChecksTest, AcidNeedsASawOrSquareOscillator) {
    const juce::String filter = R"({"resonance": 0.8})", envelope = R"({"sustain": 0.1})";
    const juce::String mod = R"({"source": 7010, "dest": 7011, "destParam": "cutoff"})";
    EXPECT_TRUE(checkAcid(acidResponse(filter, envelope, mod, R"({"waveform": "Square"})")).pass);
    EXPECT_TRUE(checkAcid(acidResponse(filter, envelope, mod, R"({"waveform": 2})")).pass) << "index 2 is Saw";

    const auto sine = checkAcid(acidResponse(filter, envelope, mod, R"({"waveform": "Sine"})"));
    EXPECT_FALSE(sine.pass);
    EXPECT_TRUE(sine.reason.contains("Saw or Square")) << sine.reason;
    EXPECT_FALSE(checkAcid(acidResponse(filter, envelope, mod, R"({})")).pass) << "the default waveform is a Sine";
}

TEST(SoundShapeChecksTest, AcidAcceptsAnExistingOscillatorNodeWithASawWaveform) {
    const auto existing = parse(R"({"nodes": [{"id": 1, "type": "Oscillator", "params": {"waveform": "Saw"}},
        {"id": 1003, "type": "Filter", "params": {"resonance": 0.8}}, {"id": 1004, "type": "ADSR",
        "params": {"sustain": 0.1}}], "connections": []})");
    const auto response = parse(R"({"modulations": [{"source": 1004, "dest": 1003, "destParam": "cutoff"}]})");
    EXPECT_TRUE(checkAcid(response, existing).pass);
    const auto sineExisting = parse(R"({"nodes": [{"id": 1, "type": "Oscillator"},
        {"id": 1003, "type": "Filter", "params": {"resonance": 0.8}}, {"id": 1004, "type": "ADSR",
        "params": {"sustain": 0.1}}], "connections": []})");
    EXPECT_FALSE(checkAcid(response, sineExisting).pass);
}

// -- one player per part -----------------------------------------------------------------------------

namespace {

// A Poly Sequencer (7100) wired to track "Bass"'s instrument 7001 (when `wired`), plus `clipOps` in timelineOps.
juce::var sequencerPlan(bool wired, const juce::String& clipOps, const juce::String& velocities = "[120, 80, 60]") {
    juce::String steps;
    const auto vel = parse(velocities);
    for (int i = 0; i < vel.size(); ++i)
        steps += juce::String(i > 0 ? "," : "") + R"({"pitch": 36, "velocity": )" + vel[i].toString() + "}";
    return parse(R"({"mode": "merge", "nodes": [{"id": 7100, "type": "Poly Sequencer", "state": {"steps": [)" + steps +
                 R"(]}}], "connections": [)" +
                 (wired ? R"({"src": 7100, "srcPort": 0, "dst": 7001, "dstPort": 0})" : "") +
                 R"(], "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator",
        "instrumentId": 7001})" +
                 clipOps + "]}");
}

const char* kBassClip = R"(, {"op": "placeClips", "track": "Bass", "clips": [{"startBeat": 0, "lengthBeats": 4,
    "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 36, "velocity": 100}]}]})";

int noteCount(const juce::var& response) {
    int count = 0;
    for (const auto& op : *response["timelineOps"].getArray())
        if (auto* clips = op["clips"].getArray())
            for (const auto& clip : *clips)
                if (auto* notes = clip["notes"].getArray())
                    count += notes->size();
    return count;
}

} // namespace

TEST(SoundShapeChecksTest, ASequencerPlusClipNotesOnTheSameTrackDropsTheClipNotes) {
    const auto response = sequencerPlan(true, kBassClip);
    ASSERT_EQ(noteCount(response), 1);
    juce::StringArray notes;
    const auto fixed = dropDoubledClipNotes(response, notes);
    EXPECT_EQ(noteCount(fixed), 0);
    ASSERT_EQ(notes.size(), 1);
    EXPECT_TRUE(notes[0].contains("Bass")) << notes[0];
    EXPECT_EQ(noteCount(response), 1) << "the input is not modified";
}

TEST(SoundShapeChecksTest, ASequencerOnlyPlanIsUntouched) {
    juce::StringArray notes;
    const auto response = sequencerPlan(true, "");
    EXPECT_EQ(juce::JSON::toString(dropDoubledClipNotes(response, notes)), juce::JSON::toString(response));
    EXPECT_TRUE(notes.isEmpty());
}

TEST(SoundShapeChecksTest, AClipsOnlyPlanKeepsItsNotes) {
    juce::StringArray notes;
    const auto response = sequencerPlan(false, kBassClip);
    EXPECT_EQ(noteCount(dropDoubledClipNotes(response, notes)), 1) << "a sequencer that feeds nothing is no player";
    EXPECT_TRUE(notes.isEmpty());
}

TEST(SoundShapeChecksTest, ClipNotesOnAnotherTrackSurvive) {
    juce::StringArray notes;
    const auto response = sequencerPlan(true, R"(, {"op": "placeClips", "track": "Keys", "clips": [{"startBeat": 0,
        "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 60}]}]})");
    EXPECT_EQ(noteCount(dropDoubledClipNotes(response, notes)), 1);
    EXPECT_TRUE(notes.isEmpty());
}

TEST(SoundShapeChecksTest, AnIndexSelectorOnTheDrivenNewTrackDropsTheClipNotes) {
    juce::StringArray notes;
    // Two existing tracks, so the new "Bass" track is index 2.
    const auto response =
        sequencerPlan(true, R"(, {"op": "placeClips", "track": {"index": 2}, "clips": [{"startBeat": 0,
        "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 36}]}]})");
    ASSERT_EQ(noteCount(response), 1);
    EXPECT_EQ(noteCount(dropDoubledClipNotes(response, notes, 2)), 0);
    ASSERT_EQ(notes.size(), 1);
    EXPECT_TRUE(notes[0].contains("Bass")) << notes[0];
}

TEST(SoundShapeChecksTest, AnIndexSelectorListedBeforeTheTrackItNamesStillDropsTheNotes) {
    // Track-creating ops run first whatever the list order, so a clip op listed before them still lands on the track.
    juce::StringArray notes;
    auto response = sequencerPlan(true, R"(, {"op": "placeClips", "track": {"index": 2}, "clips": [{"startBeat": 0,
        "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 36}]}]})");
    auto* ops = response["timelineOps"].getArray();
    ops->move(ops->size() - 1, 0);
    EXPECT_EQ(noteCount(dropDoubledClipNotes(response, notes, 2)), 0);
    EXPECT_EQ(notes.size(), 1);
}

TEST(SoundShapeChecksTest, AnIndexSelectorOnAnotherTrackKeepsItsNotes) {
    juce::StringArray notes;
    const auto response =
        sequencerPlan(true, R"(, {"op": "placeClips", "track": {"index": 1}, "clips": [{"startBeat": 0,
        "notes": [{"startBeat": 0, "lengthBeats": 1, "pitch": 60}]}]})");
    EXPECT_EQ(noteCount(dropDoubledClipNotes(response, notes, 2)), 1) << "index 1 is an existing track";
    EXPECT_TRUE(notes.isEmpty());
    EXPECT_EQ(noteCount(dropDoubledClipNotes(response, notes, 0)), 1) << "index 1 is past the one new track";
    EXPECT_TRUE(notes.isEmpty());
}

TEST(SoundShapeChecksTest, AMidiClipOnTheDrivenTrackIsRemoved) {
    const auto opCount = [](const juce::var& response) { return response["timelineOps"].getArray()->size(); };
    for (const char* selector : {R"("Bass")", R"({"index": 3})"}) {
        juce::StringArray notes;
        const auto response = sequencerPlan(true, juce::String(R"(, {"op": "placeMidiClip", "track": )") + selector +
                                                      R"(, "startBeat": 0, "midBase64": "TVRoZA=="})");
        ASSERT_EQ(opCount(response), 2);
        const auto fixed = dropDoubledClipNotes(response, notes, 3);
        EXPECT_EQ(opCount(fixed), 1) << selector;
        ASSERT_EQ(notes.size(), 1) << selector;
        EXPECT_TRUE(notes[0].contains("Bass") && notes[0].contains("MIDI clip")) << notes[0];
    }
}

TEST(SoundShapeChecksTest, AMidiClipOnAnotherTrackStays) {
    juce::StringArray notes;
    const auto response = sequencerPlan(true, R"(, {"op": "placeMidiClip", "track": "Keys", "startBeat": 0,
        "midBase64": "TVRoZA=="}, {"op": "placeMidiClip", "track": {"index": 0}, "startBeat": 0,
        "midBase64": "TVRoZA=="})");
    EXPECT_EQ(dropDoubledClipNotes(response, notes, 3)["timelineOps"].getArray()->size(), 3);
    EXPECT_TRUE(notes.isEmpty());
}

TEST(SoundShapeChecksTest, FlatAccentsAreNotedWhenAccentsWereAsked) {
    const auto flat = sequencerPlan(true, "", "[100, 100, 105]");
    const auto check = checkAccents(flat, "16-step acid bassline on a poly sequencer with accents");
    EXPECT_FALSE(check.pass);
    EXPECT_TRUE(check.reason.contains("flat")) << check.reason;
    EXPECT_TRUE(checkAccents(sequencerPlan(true, ""), "make it PUNCHY, a real Groove").pass)
        << "the words match in any case; the default spread is wide";
    EXPECT_TRUE(checkAccents(flat, "a bassline on a poly sequencer").pass) << "accents were not asked for";
}

TEST(SoundShapeChecksTest, SpreadAccentsPass) {
    EXPECT_TRUE(checkAccents(sequencerPlan(true, "", "[120, 80, 60]"), "a bassline with accents").pass);
    EXPECT_FALSE(checkAccents(sequencerPlan(true, "", "[90, 100, 105]"), "an accented bassline").pass);
    EXPECT_FALSE(checkAccents(sequencerPlan(true, "", "[100, 100]"), "a bassline with groove").pass);
}

// -- a sequencer's cable and Run ---------------------------------------------------------------------

TEST(SoundShapeChecksTest, ASequencerCableToATracksInstrumentBecomesAMidiCableAndTheSequencerRuns) {
    const auto response = sequencerPlan(true, "");
    juce::StringArray notes;
    const auto fixed = repairSequencerWiring(response, notes);
    const auto cable = fixed["connections"][0];
    EXPECT_EQ((int)cable["srcPort"], -1);
    EXPECT_EQ((int)cable["dstPort"], -1);
    EXPECT_EQ((int)fixed["nodes"][0]["params"]["run"], 1);
    EXPECT_EQ(notes.size(), 2) << notes.joinIntoString("; ");
    EXPECT_EQ((int)response["connections"][0]["srcPort"], 0) << "the input is not modified";
}

TEST(SoundShapeChecksTest, ASequencerAlsoFeedsItsTracksEnvelopeSoTheEnvelopeOpens) {
    const auto response = parse(R"({"nodes": [{"id": 7100, "type": "Poly Sequencer"}],
        "connections": [{"src": 7100, "srcPort": -1, "dst": 7001, "dstPort": -1}],
        "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator", "instrumentId": 7001,
                         "envelope": {"id": 7003}}]})");
    juce::StringArray notes;
    const auto fixed = repairSequencerWiring(response, notes);
    ASSERT_EQ(fixed["connections"].size(), 2);
    EXPECT_EQ((int)fixed["connections"][1]["src"], 7100);
    EXPECT_EQ((int)fixed["connections"][1]["dst"], 7003);
    EXPECT_EQ((int)fixed["connections"][1]["srcPort"], -1);
    EXPECT_EQ((int)fixed["connections"][1]["dstPort"], -1);
    EXPECT_EQ(response["connections"].size(), 1) << "the input is not modified";
    juce::StringArray again;
    EXPECT_EQ(repairSequencerWiring(fixed, again)["connections"].size(), 2) << "an existing cable is not doubled";
}

TEST(SoundShapeChecksTest, ARunTheResponseStatedAndAnAlreadyMidiCableAreLeftAlone) {
    auto response = sequencerPlan(true, "");
    auto* node = response["nodes"][0].getDynamicObject();
    node->setProperty("params", parse(R"({"run": 0})"));
    auto* cable = response["connections"][0].getDynamicObject();
    cable->setProperty("srcPort", -1);
    cable->setProperty("dstPort", -1);
    juce::StringArray notes;
    const auto fixed = repairSequencerWiring(response, notes);
    EXPECT_EQ((int)fixed["nodes"][0]["params"]["run"], 0) << "a stated run is the model's choice";
    EXPECT_TRUE(notes.isEmpty());
}

TEST(SoundShapeChecksTest, ANonSequencerCableOrAnUnwiredSequencerIsUntouched) {
    const auto plain = parse(R"({"nodes": [{"id": 1, "type": "LFO"}, {"id": 7100, "type": "Sequencer"}],
        "connections": [{"src": 1, "srcPort": 0, "dst": 7001, "dstPort": 0}],
        "timelineOps": [{"op": "addInstrumentTrack", "name": "Bass", "instrument": "Oscillator",
                         "instrumentId": 7001}]})");
    juce::StringArray notes;
    EXPECT_EQ(juce::JSON::toString(repairSequencerWiring(plain, notes)), juce::JSON::toString(plain));
    EXPECT_TRUE(notes.isEmpty());
    const auto toExisting = parse(R"({"nodes": [{"id": 7100, "type": "Sequencer"}],
        "connections": [{"src": 7100, "srcPort": 0, "dst": 12, "dstPort": 0}], "timelineOps": []})");
    EXPECT_EQ(juce::JSON::toString(repairSequencerWiring(toExisting, notes)), juce::JSON::toString(toExisting))
        << "only a cable to a track this plan builds is repaired";
}

// -- checkWobbleExisting ----------------------------------------------------------------------------

TEST(SoundShapeChecksTest, WobbleExistingPassesForAnLfoOnTheExistingFiltersCutoff) {
    const auto check = checkWobbleExisting(parse(R"({"nodes": [{"id": 2000, "type": "LFO"}], "mode": "merge",
        "modulations": [{"source": 2000, "dest": 1003, "destParam": "cutoff"}]})"),
                                           parse(kExistingPatch));
    EXPECT_TRUE(check.pass) << check.reason;
}

TEST(SoundShapeChecksTest, WobbleExistingFailsForASecondVoiceOrAPitchVibrato) {
    const auto existing = parse(kExistingPatch);
    EXPECT_FALSE(checkWobbleExisting(parse(R"({"nodes": [{"id": 4, "type": "LFO"}], "timelineOps":
        [{"op": "addInstrumentTrack", "name": "Wobble Bass", "inserts": [{"type": "Filter", "id": 2}]}],
        "modulations": [{"source": 4, "dest": 2, "destParam": "cutoff"}]})"),
                                     existing)
                     .pass);
    EXPECT_FALSE(checkWobbleExisting(parse(R"({"nodes": [{"id": 4, "type": "LFO"}],
        "modulations": [{"source": 4, "dest": 1003, "destParam": "resonance"}]})"),
                                     existing)
                     .pass);
}

namespace {

juce::var patternPlan(const juce::String& instrument, const juce::String& clips) {
    return juce::JSON::parse(R"({"timelineOps": [{"op": "addInstrumentTrack", "name": "Kick", "instrument": ")" +
                             instrument + R"("}, {"op": "placeClips", "track": "Kick", "clips": [)" + clips + "]}]}");
}

juce::String noteJson(double start, int pitch) {
    return R"({"startBeat": )" + juce::String(start) + R"(, "lengthBeats": 0.5, "pitch": )" + juce::String(pitch) +
           R"(, "velocity": 100})";
}

juce::String clipJson(double start, double length, const juce::String& notes) {
    return R"({"startBeat": )" + juce::String(start) + R"(, "lengthBeats": )" + juce::String(length) +
           R"(, "notes": [)" + notes + "]}";
}

juce::String kickBar(int pitch = 36) {
    return noteJson(0, pitch) + "," + noteJson(1, pitch) + "," + noteJson(2, pitch) + "," + noteJson(3, pitch);
}

} // namespace

TEST(SoundShapeChecksTest, PatternPassesForOneBarClipWithAKickOnEveryBeat) {
    EXPECT_TRUE(checkPattern(patternPlan("Drum Kit", clipJson(0, 4, kickBar())), true).pass);
}

// Regression test for FRO2603: four one-beat clips with one kick each were accepted as a pattern.
TEST(SoundShapeChecksTest, PatternFailsForFourOneBeatClips) {
    juce::StringArray clips;
    for (int beat = 0; beat < 4; ++beat)
        clips.add(clipJson(beat, 1, noteJson(0, 36)));
    EXPECT_FALSE(checkPattern(patternPlan("Drum Kit", clips.joinIntoString(",")), true).pass);
}

TEST(SoundShapeChecksTest, PatternFailsForTooFewNotesAPitchNoDrumPlaysOrNoTrack) {
    EXPECT_FALSE(checkPattern(patternPlan("Drum Kit", clipJson(0, 4, noteJson(0, 36)))).pass);
    EXPECT_FALSE(checkPattern(patternPlan("Drum Kit", clipJson(0, 4, kickBar(0)))).pass);
    EXPECT_TRUE(checkPattern(patternPlan("Oscillator", clipJson(0, 4, kickBar(0)))).pass);
    EXPECT_FALSE(checkPattern(juce::JSON::parse("{}")).pass);
}

TEST(SoundShapeChecksTest, FourOnTheFloorNeedsAKickOnEveryBeat) {
    const auto snares = patternPlan("Drum Kit", clipJson(0, 4, kickBar(38)));
    EXPECT_TRUE(checkPattern(snares).pass);
    EXPECT_FALSE(checkPattern(snares, true).pass);
}

// Regression test for FRO2603: a pattern written as one clip per beat stayed four clips.
TEST(SoundShapeChecksTest, BackToBackOneBeatClipsBecomeOneBarClip) {
    juce::StringArray clips, notes;
    for (int beat = 0; beat < 4; ++beat)
        clips.add(clipJson(beat, 1, noteJson(0, 36)));
    const auto fixed = repairNotePatterns(patternPlan("Drum Kit", clips.joinIntoString(",")), "add a kick", notes);
    EXPECT_TRUE(checkPattern(fixed, true).pass) << checkPattern(fixed, true).reason;
    const auto merged = fixed["timelineOps"][1]["clips"];
    ASSERT_EQ(merged.size(), 1);
    EXPECT_DOUBLE_EQ(static_cast<double>(merged[0]["lengthBeats"]), 4.0);
    EXPECT_DOUBLE_EQ(static_cast<double>(merged[0]["notes"][3]["startBeat"]), 3.0);
    EXPECT_EQ(notes.size(), 1);
}

TEST(SoundShapeChecksTest, JoinedClipsStopAtTheNextClip) {
    juce::StringArray notes;
    const auto clips =
        clipJson(0, 1, noteJson(0, 36)) + "," + clipJson(1, 1, noteJson(0, 36)) + "," + clipJson(3, 4, noteJson(0, 36));
    const auto fixed = repairNotePatterns(patternPlan("Oscillator", clips), "", notes);
    ASSERT_EQ(fixed["timelineOps"][1]["clips"].size(), 2);
    EXPECT_DOUBLE_EQ(static_cast<double>(fixed["timelineOps"][1]["clips"][0]["lengthBeats"]), 3.0);
}

// Regression test for FRO2603: a drum note at pitch 0 plays nothing.
TEST(SoundShapeChecksTest, ANoteNoDrumPlaysMovesToTheDrumTheTrackOrRequestNames) {
    const auto pitchAfter = [](const juce::String& track, const juce::String& request) {
        auto plan = juce::JSON::toString(patternPlan("Drum Kit", clipJson(0, 4, noteJson(0, 0))))
                        .replace("\"Kick\"", "\"" + track + "\"");
        juce::StringArray notes;
        const auto fixed = repairNotePatterns(juce::JSON::parse(plan), request, notes);
        EXPECT_EQ(notes.size(), 1);
        return static_cast<int>(fixed["timelineOps"][1]["clips"][0]["notes"][0]["pitch"]);
    };
    EXPECT_EQ(pitchAfter("Snare", "add a kick"), 38);
    EXPECT_EQ(pitchAfter("Drums", "add some hats"), 42);
    EXPECT_EQ(pitchAfter("Drums", "add a clap"), 39);
    EXPECT_EQ(pitchAfter("Drums", "do that"), 36);
}

TEST(SoundShapeChecksTest, APlayablePatternOrANonDrumPitchIsLeftAlone) {
    juce::StringArray notes;
    for (const auto& plan :
         {patternPlan("Drum Kit", clipJson(0, 4, kickBar())), patternPlan("Oscillator", clipJson(0, 4, kickBar(0))),
          patternPlan("Oscillator", clipJson(0, 1, noteJson(0, 40))),
          patternPlan("Oscillator", clipJson(0, 2, noteJson(0, 40)) + "," + clipJson(4, 2, noteJson(0, 40)))})
        EXPECT_EQ(juce::JSON::toString(repairNotePatterns(plan, "add a kick", notes)), juce::JSON::toString(plan));
    EXPECT_TRUE(notes.isEmpty());
}

TEST(SoundShapeChecksTest, JoinedClipsReadATimelineBeatWrittenInsideAOneBeatClip) {
    juce::StringArray clips, notes;
    for (int beat = 0; beat < 4; ++beat)
        clips.add(clipJson(beat, 1, noteJson(beat, 36)));
    const auto fixed = repairNotePatterns(patternPlan("Drum Kit", clips.joinIntoString(",")), "", notes);
    EXPECT_TRUE(checkPattern(fixed, true).pass) << checkPattern(fixed, true).reason;
}
