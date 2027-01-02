// ---------------------------------------------------------------------------------------------
// Patch format: type-name fidelity, paramID stability, schemaVersion + node uuid,
// the authorable-module allowlist, and the reserved "timeline" key.
// ---------------------------------------------------------------------------------------------
#include "AIStateMapperTestHelpers.h"
#include "Modules/ModuleBase.h"
#include <gtest/gtest.h>
#include <map>

namespace {

// The only factory key that cannot round-trip, and why: "Mod Slot" is a SECOND registration of
// AttenuverterModule under the name the modulation UI uses. The two produce an identical
// processor with nothing on it to tell them apart, so a Mod Slot necessarily serializes as
// "Attenuverter" — and, since applyJSONToGraph builds attenuverter chains itself from the
// "modulations" array, nothing is lost by that.
//
// Nothing else belongs here. A new entry means some module's saved type string does not name a
// module the factory can rebuild, which is the class of bug that silently turned every saved Poly
// Sequencer into a mono Sequencer.
const std::map<juce::String, juce::String> kFactoryTypeNameAliases = {{"Mod Slot", "Attenuverter"}};

juce::String sortedParamIds(juce::AudioProcessor& processor) {
    juce::StringArray ids;
    for (auto* param : processor.getParameters())
        if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(param))
            ids.add(withId->paramID);
    ids.sort(false);
    return ids.joinIntoString(", ");
}

juce::var nodeWithId(const juce::var& patch, int id) {
    if (auto* nodes = patch.getDynamicObject()->getProperty("nodes").getArray())
        for (const auto& n : *nodes)
            if ((int)n.getDynamicObject()->getProperty("id") == id)
                return n;
    return {};
}

// Navigates to schema.properties.nodes.items.properties. The schema var must outlive the returned
// pointer — every step here borrows from the object the caller is holding.
juce::DynamicObject* schemaNodeProperties(const juce::var& schema) {
    return schema.getDynamicObject()
        ->getProperty("properties")
        .getDynamicObject()
        ->getProperty("nodes")
        .getDynamicObject()
        ->getProperty("items")
        .getDynamicObject()
        ->getProperty("properties")
        .getDynamicObject();
}

juce::StringArray uuidsOf(const juce::var& patch) {
    juce::StringArray uuids;
    if (auto* nodes = patch.getDynamicObject()->getProperty("nodes").getArray())
        for (const auto& n : *nodes)
            uuids.add(n.getDynamicObject()->getProperty("uuid").toString());
    uuids.sort(false);
    return uuids;
}

} // namespace

// Every module the factory can build must serialize under the key that rebuilds it. graphToJSON
// writes getFactoryTypeName() and applyJSONToGraph feeds that string straight back to
// createModule, so any mismatch is silent data loss on every save/load AND on every structural
// undo (which replays the same JSON) — exactly what ModuleType::PolySequencer → "Sequencer" did.
TEST(AIStateMapperTest, FactoryTypeNamesRoundTrip) {
    for (const auto& key : synth::AIStateMapper::moduleFactoryTypeNames()) {
        auto module = synth::AIStateMapper::createModule(key);
        ASSERT_NE(module, nullptr) << "factory key \"" << key << "\" produced nothing";

        const juce::String serialized = synth::AIStateMapper::getFactoryTypeName(module.get());
        const auto alias = kFactoryTypeNameAliases.find(key);
        const juce::String expected = alias == kFactoryTypeNameAliases.end() ? key : alias->second;

        EXPECT_EQ(serialized, expected)
            << "createModule(\"" << key << "\") serializes as \"" << serialized
            << "\" — a saved patch would rebuild it as that instead. Fix getFactoryTypeName, or "
               "record the alias in kFactoryTypeNameAliases if the two really are one module.";

        // The serialized name must itself be rebuildable, or the node vanishes on load.
        EXPECT_NE(synth::AIStateMapper::createModule(serialized), nullptr)
            << "\"" << serialized << "\" is not resolvable by createModule";
    }
}

// The regression that motivated the fix: a Poly Sequencer used to come back as a mono Sequencer
// from every save/load and every undo.
TEST(AIStateMapperTest, PolySequencerSurvivesRoundTrip) {
    juce::AudioProcessorGraph graph;
    ASSERT_NE(graph.addNode(synth::AIStateMapper::createModule("Poly Sequencer")), nullptr);

    juce::var json = synth::AIStateMapper::graphToJSON(graph);
    EXPECT_EQ(nodeWithId(json, (int)graph.getNodes().getUnchecked(0)->nodeID.uid)
                  .getDynamicObject()
                  ->getProperty("type")
                  .toString(),
              "Poly Sequencer");

    juce::AudioProcessorGraph reloaded;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, reloaded, /*clearExisting=*/true, /*trusted=*/true));
    ASSERT_EQ(reloaded.getNumNodes(), 1);
    EXPECT_EQ(reloaded.getNodes().getUnchecked(0)->getProcessor()->getName(), "Poly Sequencer");
}

// A new Filter saves its Resonance Mode as "Whole Shape" and loads it back; a saved Filter without the key (written
// before the mode existed) loads Peak, and the same JSON on the untrusted path keeps the Whole Shape default.
TEST(AIStateMapperTest, FilterResonanceModeRoundTripsAndAnOldSaveLoadsPeak) {
    juce::AudioProcessorGraph graph;
    ASSERT_NE(graph.addNode(synth::AIStateMapper::createModule("Filter")), nullptr);
    juce::var json = synth::AIStateMapper::graphToJSON(graph);
    auto node = nodeWithId(json, (int)graph.getNodes().getUnchecked(0)->nodeID.uid);
    auto* params = node.getDynamicObject()->getProperty("params").getDynamicObject();
    ASSERT_NE(params, nullptr);
    EXPECT_EQ(params->getProperty("resonanceMode").toString(), "Whole Shape");

    auto modeOf = [](juce::AudioProcessorGraph& g) {
        auto* choice = dynamic_cast<juce::AudioParameterChoice*>(
            findParameterByID(g.getNodes().getUnchecked(0)->getProcessor(), "resonanceMode"));
        return choice != nullptr ? choice->getCurrentChoiceName() : juce::String();
    };
    juce::AudioProcessorGraph reloaded;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, reloaded, /*clearExisting=*/true, /*trusted=*/true));
    EXPECT_EQ(modeOf(reloaded), "Whole Shape");

    params->removeProperty("resonanceMode");
    juce::AudioProcessorGraph old;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, old, /*clearExisting=*/true, /*trusted=*/true));
    EXPECT_EQ(modeOf(old), "Peak");

    juce::AudioProcessorGraph authored;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, authored, /*clearExisting=*/true, /*trusted=*/false));
    EXPECT_EQ(modeOf(authored), "Whole Shape");
}

// The Parametric EQ's row: the same seventeen ids for each of its 24 bands, spelled once, and the snapshots' four.
static juce::String parametricEqParamIds() {
    juce::StringArray ids{"bypassed", "dualIO", "mix",   "muted", "outputGain",
                          "pan",      "snap3D", "snapX", "snapY", "snapZ"};
    for (int band = 1; band <= 24; ++band)
        for (const char* suffix : {"Attack", "Dyn", "Freq", "Gain", "KeyFreq", "KeyQ", "Listen", "ListenRange", "On",
                                   "Q", "Ratio", "Release", "Slope", "Start", "Thresh", "Type", "When"})
            ids.add("band" + juce::String(band) + suffix);
    ids.sort(false);
    return ids.joinIntoString(", ");
}

// Golden: the exact paramIDs every factory module exposes.
//
// paramIDs are this app's real parameter ABI — presets, undo snapshots, AI patches and (next)
// automation lanes all address parameters by these strings, and nothing else pins them. Renaming
// one compiles cleanly and silently drops that value from every patch already saved with it.
//
// TO UPDATE: read the failure, which prints the actual line in pasteable form, and replace the
// matching row below — but only once you have confirmed the change is intentional and that any
// RENAME ships with migration for existing presets. Adding a module adds a row; adding or
// removing a parameter edits one row.
TEST(AIStateMapperTest, ParamIdsGolden) {
    const std::map<juce::String, juce::String> golden = {
        {"ADSR",
         "attack, attackCurve, attackDiv, bypassed, decay, decayCurve, decayDiv, gateThreshold, hold, holdDiv, legato, "
         "muted, poly, release, releaseCurve, releaseDiv, snap3D, snapX, snapY, snapZ, sustain, tempoSync, velocity"},
        {"Amp Env",
         "attack, attackCurve, attackDiv, bypassed, decay, decayCurve, decayDiv, gateThreshold, hold, holdDiv, legato, "
         "muted, poly, release, releaseCurve, releaseDiv, snap3D, snapX, snapY, snapZ, sustain, tempoSync, velocity"},
        {"Attenuverter", "amount, bypassed"},
        // Audio Input is a ModuleBase, so it has ModuleBase's bypass parameter. Audio
        // Output is still the graph's raw IO node and still has none.
        {"Audio Input", "bypassed"},
        {"Audio Output", ""},
        {"Bitcrusher",
         "bypassed, depth, dither, dualIO, mix, muted, outputLevel, pan, rate, snap3D, snapX, snapY, snapZ"},
        // The mixer's strip. Solo is deliberately NOT here: it is a render-time gate kept
        // in trusted extra state, never a parameter (docs/mixer/mixer.md#solo-is-a-render-time-gate).
        {"Channel Strip",
         "bypassed, dualIO, gain, muted, pan, send1Level, send1Pan, send2Level, send2Pan, send3Level, send3Pan, "
         "send4Level, send4Pan"},
        {"Chorus", "bypassed, centreDelay, depth, dualIO, feedback, mix, muted, outputLevel, pan, rate, snap3D, snapX, "
                   "snapY, snapZ"},
        {"Comparator", "bypassed, muted, snap3D, snapX, snapY, snapZ, trigThreshold"},
        {"Compressor",
         "attack, bypassed, dualIO, knee, makeupGain, mix, muted, pan, ratio, release, snap3D, snapX, snapY, "
         "snapZ, threshold"},
        {"Multiband Compressor",
         "bypassed, depth, downward, dualIO, highGain, highSplit, lowGain, lowSplit, midGain, muted, "
         "outputLevel, pan, snap3D, snapX, snapY, snapZ, threshold, time, upward"},
        {"Delay", "bypassed, dualIO, feedback, mix, muted, outputLevel, pan, pingPong, snap3D, snapX, snapY, snapZ, "
                  "tempoSync, time, timeDiv"},
        {"Distortion",
         "bypassed, drive, dualIO, mix, muted, outputLevel, oversampling, pan, snap3D, snapX, snapY, snapZ, "
         "type"},
        {"Drum Kit",
         "bypassed, clapDecay, clapLevel, clapRecorded, clapTune, clipDensity, clipVariation, closedDecay, "
         "cowbellDecay, cowbellLevel, cowbellRecorded, cowbellTune, cymbalDecay, cymbalLevel, cymbalRecorded, "
         "cymbalTune, dualIO, followSongKey, hatLevel, hatRecorded, hatTune, kickDecay, kickLevel, "
         "kickRecorded, kickTune, level, muted, openDecay, pad10Decay, pad10Level, pad10Start, pad10Tune, "
         "pad11Decay, pad11Level, pad11Start, pad11Tune, pad12Decay, pad12Level, pad12Start, pad12Tune, "
         "pad13Decay, pad13Level, pad13Start, pad13Tune, pad14Decay, pad14Level, pad14Start, pad14Tune, "
         "pad15Decay, pad15Level, pad15Start, pad15Tune, pad16Decay, pad16Level, pad16Start, pad16Tune, "
         "pad17Decay, pad17Level, pad17Start, pad17Tune, pad18Decay, pad18Level, pad18Start, pad18Tune, "
         "pad19Decay, pad19Level, pad19Start, pad19Tune, pad1Decay, pad1Level, pad1Start, pad1Tune, pad20Decay, "
         "pad20Level, pad20Start, pad20Tune, pad21Decay, pad21Level, pad21Start, pad21Tune, pad22Decay, "
         "pad22Level, pad22Start, pad22Tune, pad23Decay, pad23Level, pad23Start, pad23Tune, pad24Decay, "
         "pad24Level, pad24Start, pad24Tune, pad25Decay, pad25Level, pad25Start, pad25Tune, pad26Decay, "
         "pad26Level, pad26Start, pad26Tune, pad27Decay, pad27Level, pad27Start, pad27Tune, pad28Decay, "
         "pad28Level, pad28Start, pad28Tune, pad29Decay, pad29Level, pad29Start, pad29Tune, pad2Decay, "
         "pad2Level, pad2Start, pad2Tune, pad30Decay, pad30Level, pad30Start, pad30Tune, pad31Decay, "
         "pad31Level, pad31Start, pad31Tune, pad32Decay, pad32Level, pad32Start, pad32Tune, pad3Decay, "
         "pad3Level, pad3Start, pad3Tune, pad4Decay, pad4Level, pad4Start, pad4Tune, pad5Decay, pad5Level, "
         "pad5Start, pad5Tune, pad6Decay, pad6Level, pad6Start, pad6Tune, pad7Decay, pad7Level, pad7Start, "
         "pad7Tune, pad8Decay, pad8Level, pad8Start, pad8Tune, pad9Decay, pad9Level, pad9Start, pad9Tune, "
         "snap3D, snapX, snapY, snapZ, snareDecay, snareLevel, snareRecorded, snareTune, tomDecay, tomLevel, "
         "tomRecorded, tomTune"},
        {"Drum Sequencer", "bpm, bypassed, chance, density, pattern, run, swing, syncToTransport, variation"},
        {"Envelope Follower", "attack, bypassed, detection, muted, release, sensitivity, snap3D, snapX, snapY, snapZ"},
        {"External MIDI", "bypassed, channel, deviceIndex"},
        {"Filter", "bypassed, cutoff, depth, drive, dualIO, filterType, keyTrack, mix, morph3d, morph4, morph4d, "
                   "morph5, morph5d, morph6, morph6d, morphX, morphY, morphZ, muted, outputLevel, pan, poly, "
                   "resonance, resonanceMode, shift, snap3D, snapX, snapY, snapZ"},
        {"Filter Env",
         "attack, attackCurve, attackDiv, bypassed, decay, decayCurve, decayDiv, gateThreshold, hold, holdDiv, legato, "
         "muted, poly, release, releaseCurve, releaseDiv, snap3D, snapX, snapY, snapZ, sustain, tempoSync, velocity"},
        {"Flanger", "bypassed, centreDelay, depth, dualIO, feedback, mix, muted, outputLevel, pan, rate, snap3D, "
                    "snapX, snapY, snapZ"},
        {"Gate", "attack, bypassed, dualIO, hold, mix, muted, outputLevel, pan, range, release, snap3D, snapX, snapY, "
                 "snapZ, threshold"},
        {"Hardware", "bypassed, channel, dualIO, muted, sendOwnKeys"},
        // The host module has no parameters of its own beyond bypass/mute — the hosted
        // plugin's own parameters are exposed to the graph separately, as automation lanes.
        {"Hosted Plugin", "bypassed, dualIO, muted, snap3D, snapX, snapY, snapZ"},
        {"LFO", "bipolar, bypassed, fadeIn, glide, level, mode, morph3d, morph4, morph4d, morph5, morph5d, morph6, "
                "morph6d, morphX, morphY, morphZ, muted, phase, rateHz, rateSync, retrig, shape, snap3D, snapX, snapY, "
                "snapZ"},
        {"Limiter",
         "bypassed, ceiling, dualIO, inputGain, muted, pan, release, snap3D, snapX, snapY, snapZ, threshold"},
        {"MIDI CC", "bypassed, controller, muted"},
        {"MIDI Keyboard", "bypassed, octave"},
        // The four Macro I/O port node types: pure pass-throughs, so the inherited
        // "bypassed" is the whole parameter set — same reasoning as Rec Tap/Track In/Track Audio,
        // the reference pattern these follow (no "muted": nothing here for it to silence beyond
        // what bypass already covers).
        {"Macro In", "bypassed"},
        {"Macro MIDI In", "bypassed"},
        {"Macro MIDI Out", "bypassed"},
        {"Macro Out", "bypassed"},
        // The hidden node of a macro's snapshots: the ring, and nothing that makes a sound.
        {"Macro Snapshots", "bypassed, snap3D, snapX, snapY, snapZ"},
        {"Macros", "bypassed, macro1, macro10, macro10Bipolar, macro11, macro11Bipolar, macro12, "
                   "macro12Bipolar, macro13, macro13Bipolar, macro14, macro14Bipolar, macro15, "
                   "macro15Bipolar, macro16, macro16Bipolar, macro1Bipolar, macro2, macro2Bipolar, "
                   "macro3, macro3Bipolar, macro4, macro4Bipolar, macro5, macro5Bipolar, macro6, "
                   "macro6Bipolar, macro7, macro7Bipolar, macro8, macro8Bipolar, macro9, macro9Bipolar, "
                   "macroCount, muted"},
        // The mix bus: a fader and a mute, no pan.
        {"Master", "bypassed, dualIO, gain, muted, safetyLimiter"},
        {"Mallet",
         "brightness, bypassed, damping, decay, dualIO, fine, followSongKey, hardness, level, material, muted, "
         "release, resonator, scale, scaleNotes, scaleRoot, snap3D, snapX, snapY, snapZ, songKey, tremolo, "
         "tune, velBright"},
        {"Math", "bypassed, clip, muted, snap3D, snapX, snapY, snapZ"},
        {"Midi Input", ""},
        {"Mod Slot", "amount, bypassed"},
        {"Noise", "bypassed, color, level, muted, noiseType, poly, snap3D, snapX, snapY, snapZ"},
        {"Oscillator",
         "blend, bypassed, coarse, detune, dualIO, fine, fixedRate, followSongKey, glide, glideCurve, "
         "glideMode, legato, level, muted, octave, pan, phase, poly, pulseWidth, randomPhase, rateMode, scale, "
         "scaleNotes, scaleRoot, snap3D, snapX, snapY, snapZ, songKey, unison, waveform, width"},
        {"Parametric EQ", parametricEqParamIds()},
        {"Phaser", "bypassed, centreFreq, depth, dualIO, feedback, mix, muted, outputLevel, pan, rate, snap3D, "
                   "snapX, snapY, snapZ"},
        {"Pitch Shifter",
         "bypassed, dualIO, feedback, fine, mix, muted, outputLevel, pan, pitch, shiftHz, shiftMode, snap3D, "
         "snapX, snapY, snapZ, window"},
        {"Pluck", "body, brightness, bypassed, decay, decayTrack, dualIO, fine, followSongKey, level, muted, "
                  "pickHardness, pickPosition, release, scale, scaleNotes, scaleRoot, snap3D, snapX, snapY, snapZ, "
                  "songKey, stiffness, tune, velBright"},
        {"Poly MIDI", "bypassed, velToGate, voiceSteal"},
        // A pass-through has nothing to tweak: the inherited bypass is the whole parameter set
        // (and there is deliberately no mute — muting a tap would silence the patch, which is
        // not what a recorder is for).
        {"Rec Tap", "bypassed"},
        {"Poly Sequencer",
         "bpm, bypassed, chance, followSongKey, gate, rate, run, scale, scaleRoot, steps, syncToTransport, "
         "transpose, velocity"},
        {"Reverb", "bypassed, damping, dualIO, mix, muted, outputLevel, pan, preDelay, roomSize, snap3D, snapX, snapY, "
                   "snapZ, width"},
        {"Ring Modulator",
         "bypassed, character, drive, dualIO, mix, muted, outputLevel, oversampling, pan, snap3D, snapX, snapY, "
         "snapZ"},
        {"Sample & Hold",
         "bypassed, clock, holdMode, level, muted, offset, rate, slew, snap3D, snapX, snapY, snapZ, source, "
         "trigThreshold"},
        {"Sampler",
         "attack, blend, bypassed, chords, density, detune, dualIO, end, feel, fine, followSongKey, glide, "
         "grainShape, grainSize, level, loop, mono, muted, pitch, pitchSpread, playMode, release, releaseSound, "
         "reverse, rootNote, sampleGlide, scale, scaleNotes, scaleRoot, scan, snap3D, snapX, snapY, snapZ, "
         "songKey, spray, start, stereoSpread, tone, unison, voices, width"},
        {"Sequencer",
         "bpm, bypassed, chance, followSongKey, gate, rate, run, scale, scaleRoot, steps, syncToTransport, "
         "transpose, velocity"},
        // Every playback value it needs (gain, fades, trim) lives on the CLIP, not on the node,
        // so the inherited bypass is the whole parameter set — and there is deliberately no mute,
        // since a muted track is a document state the module already honours.
        {"Track Audio", "bypassed"},
        {"Track In", "bypassed"},
        {"VCA", "bypassed, dualIO, gain, muted, poly, snap3D, snapX, snapY, snapZ"},
        {"Voice Mixer", "bypassed, dualIO, level"},
        {"Wavetable",
         "blend, bypassed, coarse, detune, dualIO, fine, fmAmount, fmRatio, followSongKey, importMode, "
         "interpolation, level, muted, octave, pan, phase, poly, position, randomPhase, scale, scaleNotes, scaleRoot, "
         "snap3D, snapX, snapY, snapZ, songKey, spread, stack, subLevel, subOctave, "
         "subShape, syncMode, table, unison, warp, warpAmount, width"},
    };

    const auto keys = synth::AIStateMapper::moduleFactoryTypeNames();
    EXPECT_EQ((int)golden.size(), keys.size()) << "a module was added to or removed from the factory";

    for (const auto& key : keys) {
        auto module = synth::AIStateMapper::createModule(key);
        ASSERT_NE(module, nullptr);
        const juce::String actual = sortedParamIds(*module);

        auto pinned = golden.find(key);
        if (pinned == golden.end()) {
            ADD_FAILURE() << "new module \"" << key << "\" — add this row to the golden:\n        {\"" << key
                          << "\", \"" << actual << "\"},";
            continue;
        }

        EXPECT_EQ(actual, pinned->second)
            << "paramIDs changed for \"" << key << "\". If that is intended, replace its row with:\n        {\"" << key
            << "\", \"" << actual << "\"},";
    }
}

// Golden: exactly which module types the model is allowed to author.
//
// The list is DERIVED from the factory, so registering a module makes it model-authorable by
// default — which is the wrong default for anything that names an external resource or carries
// privileged state (a hosted plugin, a timeline feed). This test exists to make that a decision:
// any registration changes the list and MUST consciously update the golden below, either by adding
// the new type here or by adding it to kNonAuthorableModuleTypes in AIStateMapper/AIStateMapperInternal.h.
TEST(AIStateMapperTest, AuthorableModuleTypesGolden) {
    const juce::StringArray golden = {"ADSR",          "Amp Env",
                                      "Audio Input",   "Audio Output",
                                      "Bitcrusher",    "Chorus",
                                      "Comparator",    "Compressor",
                                      "Delay",         "Distortion",
                                      "Drum Kit",      "Envelope Follower",
                                      "External MIDI", "Filter",
                                      "Filter Env",    "Flanger",
                                      "Gate",          "LFO",
                                      "Limiter",       "MIDI CC",
                                      "MIDI Keyboard", "Macros",
                                      "Mallet",        "Math",
                                      "Midi Input",    "Multiband Compressor",
                                      "Noise",         "Oscillator",
                                      "Parametric EQ", "Phaser",
                                      "Pitch Shifter", "Pluck",
                                      "Poly MIDI",     "Poly Sequencer",
                                      "Reverb",        "Ring Modulator",
                                      "Sample & Hold", "Sampler",
                                      "Sequencer",     "VCA",
                                      "Voice Mixer",   "Wavetable"};

    const auto actual = synth::AIStateMapper::authorableModuleTypes();
    EXPECT_EQ(actual.joinIntoString(", "), golden.joinIntoString(", "))
        << "the set of model-authorable modules changed — update this golden deliberately";

    // The deliberate exclusions, stated positively so a silent removal of the deny set fails.
    EXPECT_FALSE(actual.contains("Attenuverter"));
    EXPECT_FALSE(actual.contains("Mod Slot"));
    // The timeline feed. Registered in the factory (our own saves round-trip it) but never
    // offered to a model — and refused outright by validatePatch on the untrusted path rather than
    // merely omitted from the schema.
    EXPECT_FALSE(actual.contains("Track In"));
    // The audio-take tap. Registered in the factory (a patch with one has to round-trip)
    // but never offered to a model, and refused outright by validatePatch on the untrusted path —
    // it names a file path on disk, so authoring one is authoring a write target.
    EXPECT_FALSE(actual.contains("Rec Tap"));
    // The audio-track player. Same reasoning from the other direction — it plays whatever
    // clips the track bound to it names, so authoring one is choosing what gets read off disk.
    EXPECT_FALSE(actual.contains("Track Audio"));
    // A hosted third-party plugin. The strongest exclusion on this list — the node's
    // "state" is an opaque byte blob fed straight to AudioPluginInstance::setStateInformation, and
    // its identity selects which binary the host loads. This EXPECT_FALSE is what makes the
    // untrusted-unreachable mechanism cover hosting: the type is refused by validatePatch on the
    // untrusted path, not merely omitted from the schema.
    EXPECT_FALSE(actual.contains("Hosted Plugin"));
    // A Macro's audio/CV inlet/outlet jack (Macro I/O). Registered in the factory (our own
    // saves round-trip one) but never offered to a model, and refused outright by validatePatch on
    // the untrusted path — its macro membership is keyed by node uuid, which is trusted-only, so a
    // model-authored one could never resolve to a real macro's port list.
    EXPECT_FALSE(actual.contains("Macro In"));
    EXPECT_FALSE(actual.contains("Macro Out"));
    // A Macro's MIDI inlet/outlet jack — same reasoning as "Macro In"/"Macro Out" from the other
    // signal type.
    EXPECT_FALSE(actual.contains("Macro MIDI In"));
    EXPECT_FALSE(actual.contains("Macro MIDI Out"));
    // A macro's snapshots, for the same reason as snapshots on a node: app data, bound to a macro by uuid.
    EXPECT_FALSE(actual.contains("Macro Snapshots"));
    // The mixer's strip and bus (docs/mixer/mixer.md#ai-authorability). "The AI can build a channel" is an
    // app-side action the model invokes, never a node it writes.
    EXPECT_FALSE(actual.contains("Channel Strip"));
    EXPECT_FALSE(actual.contains("Master"));

    // The schema hands the model exactly this list.
    const juce::var schema = synth::AIStateMapper::getPatchSchema(); // held: the chain below points into it
    const juce::var typeDef = schemaNodeProperties(schema)->getProperty("type");
    auto* typeEnum = typeDef.getDynamicObject()->getProperty("enum").getArray();
    ASSERT_NE(typeEnum, nullptr);

    juce::StringArray fromSchema;
    for (const auto& entry : *typeEnum)
        fromSchema.add(entry.toString());
    EXPECT_EQ(fromSchema.joinIntoString(", "), actual.joinIntoString(", "));
}

// "Non-authorable" must mean UNTRUSTED-UNREACHABLE, not just "absent from the
// schema". The schema enum is a hint our own backend enforces as a grammar; a patch can also come
// from a local model, a hand-edited file loaded untrusted, or any future caller that never saw the
// schema — so validatePatch refuses internal-only types itself.
TEST(AIStateMapperTest, UntrustedPatchRejectsInternalOnlyModuleTypes) {
    juce::AudioProcessorGraph graph;

    // "Hosted Plugin" is unrelated to the timeline: hosting is independent of it, so the type is
    // registered — and must therefore be refused — regardless.
    juce::StringArray internalTypes = {"Attenuverter", "Mod Slot", "Hosted Plugin"};
    internalTypes.add("Track In");
    internalTypes.add("Rec Tap");
    internalTypes.add("Track Audio");
    internalTypes.add("Macro In");
    internalTypes.add("Macro Out");
    internalTypes.add("Macro MIDI In");
    internalTypes.add("Macro MIDI Out");
    internalTypes.add("Macro Snapshots");
    internalTypes.add("Channel Strip");
    internalTypes.add("Master");
    internalTypes.add("Drum Sequencer");
    internalTypes.add("Hardware");

    for (const auto& type : internalTypes) {
        const juce::var json =
            juce::JSON::parse("{\"nodes\":[{\"id\":1,\"type\":\"" + type + "\"}],\"connections\":[]}");
        const auto result = synth::AIStateMapper::validatePatch(json, graph, /*clearExisting=*/true,
                                                                /*trusted=*/false);
        EXPECT_FALSE(result.ok) << type << " must not be creatable from an untrusted patch";
        EXPECT_EQ(result.error, synth::PatchValidationError::InternalModuleNotAllowed)
            << "rejected \"" << type << "\" as " << synth::patchValidationErrorName(result.error);
        EXPECT_TRUE(result.message.contains(type)) << "the rejection must name the offending type";

        // And the rejection is load-bearing: apply must refuse the same patch outright.
        juce::AudioProcessorGraph applyTarget;
        EXPECT_FALSE(synth::AIStateMapper::applyJSONToGraph(json, applyTarget, /*clearExisting=*/true,
                                                            /*trusted=*/false));
        EXPECT_EQ(applyTarget.getNumNodes(), 0);
    }
}

// The other half of the same rule: our OWN saves must still round-trip a Track In node, uuid
// intact — that uuid is what the timeline track binds to, so losing it orphans the track.
TEST(AIStateMapperTest, TrustedApplyRoundTripsTrackInWithStableUuid) {
    juce::AudioProcessorGraph graph;
    auto node = graph.addNode(synth::AIStateMapper::createModule("Track In"));
    ASSERT_NE(node, nullptr);

    const juce::var firstSave = synth::AIStateMapper::graphToJSON(graph);
    const auto uuids = uuidsOf(firstSave);
    ASSERT_EQ(uuids.size(), 1);
    ASSERT_FALSE(uuids[0].isEmpty());

    // graphToJSON's lazy uuid generation must have mirrored into the processor (plumbing piece 2).
    auto* mb = dynamic_cast<ModuleBase*>(node->getProcessor());
    ASSERT_NE(mb, nullptr);
    EXPECT_EQ(juce::String(mb->getNodeUuid()), uuids[0]);

    juce::AudioProcessorGraph reloaded;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(firstSave, reloaded, /*clearExisting=*/true, /*trusted=*/true));
    ASSERT_EQ(reloaded.getNumNodes(), 1);

    auto reloadedNode = reloaded.getNodes().getUnchecked(0);
    EXPECT_EQ(synth::AIStateMapper::getFactoryTypeName(reloadedNode->getProcessor()), "Track In");
    EXPECT_EQ(reloadedNode->properties["uuid"].toString(), uuids[0]);

    auto* reloadedModule = dynamic_cast<ModuleBase*>(reloadedNode->getProcessor());
    ASSERT_NE(reloadedModule, nullptr);
    EXPECT_EQ(juce::String(reloadedModule->getNodeUuid()), uuids[0])
        << "a trusted apply must mirror the adopted uuid into the processor";

    EXPECT_EQ(uuidsOf(synth::AIStateMapper::graphToJSON(reloaded)).joinIntoString(","), uuids.joinIntoString(","));
}

TEST(AIStateMapperTest, GraphToJSONEmitsSchemaVersionAndNodeUuids) {
    juce::AudioProcessorGraph graph;
    createBasicGraph(graph);

    juce::var json = synth::AIStateMapper::graphToJSON(graph);
    ASSERT_NE(json.getDynamicObject(), nullptr);
    EXPECT_EQ((int)json.getDynamicObject()->getProperty("schemaVersion"), synth::AIStateMapper::kSchemaVersion);

    auto uuids = uuidsOf(json);
    EXPECT_EQ(uuids.size(), graph.getNumNodes());
    for (const auto& uuid : uuids)
        EXPECT_FALSE(uuid.isEmpty()) << "every node must carry a uuid";

    juce::StringArray unique = uuids;
    unique.removeDuplicates(false);
    EXPECT_EQ(unique.size(), uuids.size()) << "uuids must be unique within a patch";
}

// An absent schemaVersion means 1 and gates nothing: patches written before the field existed must
// keep loading unchanged.
TEST(AIStateMapperTest, PatchWithoutSchemaVersionStillApplies) {
    juce::AudioProcessorGraph graph;
    juce::var json = juce::JSON::parse(R"({"nodes":[{"id":1,"type":"Filter"}],"connections":[]})");
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/true));
    EXPECT_EQ(graph.getNumNodes(), 1);
}

// Save → load → save on the trusted path must reproduce the same identities: this is what lets a
// long-lived reference (an automation lane, a timeline track binding) survive a preset round trip.
TEST(AIStateMapperTest, NodeUuidsAreStableAcrossTrustedRoundTrip) {
    juce::AudioProcessorGraph graph;
    createBasicGraph(graph);

    juce::var firstSave = synth::AIStateMapper::graphToJSON(graph);
    // Saving the same live graph twice must not mint new identities either.
    EXPECT_EQ(uuidsOf(synth::AIStateMapper::graphToJSON(graph)).joinIntoString(","),
              uuidsOf(firstSave).joinIntoString(","));

    juce::AudioProcessorGraph reloaded;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(firstSave, reloaded, /*clearExisting=*/true, /*trusted=*/true));

    juce::var secondSave = synth::AIStateMapper::graphToJSON(reloaded);
    EXPECT_EQ(uuidsOf(secondSave).joinIntoString(","), uuidsOf(firstSave).joinIntoString(","));
}

// Untrusted input must never dictate identity — otherwise a model could hand two nodes the same
// uuid, or claim the uuid of a node something else already points at.
TEST(AIStateMapperTest, UntrustedApplyIgnoresIncomingNodeUuids) {
    const juce::String claimed = "11111111-2222-3333-4444-555555555555";
    juce::String jsonStr = "{\"nodes\":[{\"id\":1,\"type\":\"Filter\",\"uuid\":\"" + claimed +
                           "\"},{\"id\":2,\"type\":\"Oscillator\",\"uuid\":\"" + claimed + "\"}],\"connections\":[]}";
    juce::var json = juce::JSON::parse(jsonStr);

    juce::AudioProcessorGraph untrustedGraph;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, untrustedGraph, /*clearExisting=*/true,
                                                       /*trusted=*/false));
    auto regenerated = uuidsOf(synth::AIStateMapper::graphToJSON(untrustedGraph));
    ASSERT_EQ(regenerated.size(), 2);
    for (const auto& uuid : regenerated) {
        EXPECT_FALSE(uuid.isEmpty());
        EXPECT_NE(uuid, claimed) << "a model must not be able to choose a node's identity";
    }
    EXPECT_NE(regenerated[0], regenerated[1]) << "colliding uuids must not survive the untrusted path";

    // The same JSON on the trusted path (our own preset/undo replay) keeps what it was given.
    juce::AudioProcessorGraph trustedGraph;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, trustedGraph, /*clearExisting=*/true, /*trusted=*/true));
    auto honoured = uuidsOf(synth::AIStateMapper::graphToJSON(trustedGraph));
    ASSERT_EQ(honoured.size(), 2);
    EXPECT_EQ(honoured[0], claimed);
    EXPECT_EQ(honoured[1], claimed);
}

// The model-facing schema is an invitation list: anything named in it is something the model is
// being asked to emit. The three reserved fields are ours to write, never its.
TEST(AIStateMapperTest, SchemaOmitsReservedFields) {
    const juce::var schema = synth::AIStateMapper::getPatchSchema();
    const juce::String schemaText = juce::JSON::toString(schema);

    for (const char* reserved : {"schemaVersion", "uuid", "timeline", "midiRemote"})
        EXPECT_FALSE(schemaText.contains(reserved))
            << "\"" << reserved << "\" must not appear anywhere in the model-facing patch schema";

    auto* nodeProperties = schemaNodeProperties(schema);
    ASSERT_NE(nodeProperties, nullptr);
    for (const char* reserved : {"schemaVersion", "uuid", "timeline", "midiRemote"})
        EXPECT_FALSE(nodeProperties->hasProperty(reserved)) << "node schema must not offer \"" << reserved << "\"";

    auto* rootProperties = schema.getDynamicObject()->getProperty("properties").getDynamicObject();
    ASSERT_NE(rootProperties, nullptr);
    for (const char* reserved : {"schemaVersion", "uuid", "timeline", "midiRemote"})
        EXPECT_FALSE(rootProperties->hasProperty(reserved)) << "root schema must not offer \"" << reserved << "\"";
}

// "timeline" is refused rather than ignored: the validator lets unknown keys through, so a later
// build that starts honouring timeline data would silently begin executing provider-authored
// automation against patches accepted today.
TEST(AIStateMapperTest, TimelineIsRefusedFromUntrustedPatchesOnly) {
    juce::AudioProcessorGraph graph;
    juce::var json = juce::JSON::parse(
        R"({"nodes":[{"id":1,"type":"Filter"}],"connections":[],"timeline":{"tracks":[{"clips":[]}]}})");

    auto untrusted = synth::AIStateMapper::validatePatch(json, graph, /*clearExisting=*/true, /*trusted=*/false);
    EXPECT_FALSE(untrusted.ok);
    EXPECT_EQ(untrusted.error, synth::PatchValidationError::TimelineNotAllowed);
    EXPECT_TRUE(untrusted.message.containsIgnoreCase("timeline")) << "the model must be told what to remove";
    EXPECT_EQ(synth::patchValidationErrorName(synth::PatchValidationError::TimelineNotAllowed), "TimelineNotAllowed");

    EXPECT_FALSE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/false));
    EXPECT_EQ(graph.getNumNodes(), 0) << "a refused patch must not be partially applied";

    // The SAME JSON is accepted on the trusted path — future project files ride this key.
    auto trusted = synth::AIStateMapper::validatePatch(json, graph, /*clearExisting=*/true, /*trusted=*/true);
    EXPECT_TRUE(trusted.ok) << trusted.message;
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/true));
    EXPECT_EQ(graph.getNumNodes(), 1);
}

// "midiRemote" is refused the same way "timeline" is: it is app-authored MIDI controller
// assignment data, and a provider-authored mapping could never resolve to real hardware anyway.
TEST(AIStateMapperTest, MidiRemoteKeyIsRefusedUntrusted) {
    juce::AudioProcessorGraph graph;
    juce::var json = juce::JSON::parse(
        R"({"nodes":[{"id":1,"type":"Filter"}],"connections":[],"midiRemote":{"version":1,"assignments":[],"controllers":[]}})");

    auto untrusted = synth::AIStateMapper::validatePatch(json, graph, /*clearExisting=*/true, /*trusted=*/false);
    EXPECT_FALSE(untrusted.ok);
    EXPECT_EQ(untrusted.error, synth::PatchValidationError::MidiRemoteNotAllowed);
    EXPECT_TRUE(untrusted.message.containsIgnoreCase("midiRemote")) << "the model must be told what to remove";
    EXPECT_EQ(synth::patchValidationErrorName(synth::PatchValidationError::MidiRemoteNotAllowed),
              "MidiRemoteNotAllowed");

    EXPECT_FALSE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/false));
    EXPECT_EQ(graph.getNumNodes(), 0) << "a refused patch must not be partially applied";

    // The SAME JSON is accepted on the trusted path — future project files ride this key.
    auto trusted = synth::AIStateMapper::validatePatch(json, graph, /*clearExisting=*/true, /*trusted=*/true);
    EXPECT_TRUE(trusted.ok) << trusted.message;
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/true));
    EXPECT_EQ(graph.getNumNodes(), 1);
}

// The AI few-shot examples teach the model to emit ADSR times in real seconds (attack ~0.01, decay
// ~0.15-0.3), and every one of those lands inside [0,1]. applyParamsToProcessor's untrusted-apply
// heuristic only rescales a [0,1] value the range cannot hold, and 0..5 s can hold all of them, so
// they land exactly as written.
TEST(AIStateMapperTest, UntrustedAdsrTimesLandAsRawSeconds) {
    juce::AudioProcessorGraph graph;
    juce::var json = juce::JSON::parse(
        R"({"nodes":[{"id":1,"type":"ADSR","params":{"attack":0.01,"decay":0.3,"release":0.15}}],"connections":[]})");

    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/false));
    ASSERT_EQ(graph.getNumNodes(), 1);

    auto* processor = graph.getNodes().getUnchecked(0)->getProcessor();
    auto* attack = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(processor, "attack"));
    auto* decay = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(processor, "decay"));
    auto* release = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(processor, "release"));
    ASSERT_NE(attack, nullptr);
    ASSERT_NE(decay, nullptr);
    ASSERT_NE(release, nullptr);

    EXPECT_NEAR(attack->get(), 0.01f, 1.0e-4f);
    EXPECT_NEAR(decay->get(), 0.3f, 1.0e-4f);
    EXPECT_NEAR(release->get(), 0.15f, 1.0e-4f);
}

// Only a value the range cannot hold is read as a normalized one: Filter drive is 1..10, so 1.0 is a
// legal drive and stays, 0.5 is not and becomes the middle of the range; a cutoff of 0.5 on
// 20..20000 Hz is not a legal cutoff and still rescales.
TEST(AIStateMapperTest, UntrustedRescaleOnlyFiresForValuesBelowTheRangeStart) {
    juce::AudioProcessorGraph graph;
    juce::var json = juce::JSON::parse(R"({"nodes":[{"id":1,"type":"Filter","params":{"drive":1.0,"cutoff":0.5}},)"
                                       R"({"id":2,"type":"Filter","params":{"drive":0.5}}],"connections":[]})");

    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/false));
    ASSERT_EQ(graph.getNumNodes(), 2);

    auto value = [&](int node, const char* id) {
        auto* param = dynamic_cast<juce::AudioParameterFloat*>(
            findParameterByID(graph.getNodes().getUnchecked(node)->getProcessor(), id));
        return param != nullptr ? param->get() : -1.0f;
    };
    EXPECT_NEAR(value(0, "drive"), 1.0f, 1.0e-4f) << "1.0 is a legal drive";
    EXPECT_NEAR(value(0, "cutoff"), 632.46f, 1.0f) << "0.5 Hz is not a legal cutoff";
    EXPECT_NEAR(value(1, "drive"), 5.5f, 1.0e-3f) << "0.5 is below the 1..10 range";
}
