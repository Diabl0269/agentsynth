// Which modules have snapshots, and what opting in may not change: parameter order, saved text and the jacks of a
// module that has none stored.
#include "SnapshotTestRig.h"
#include <map>
#include <set>

using namespace snapshot_test;

namespace {

enum class Standing { OptedIn, Never };

struct Row {
    Standing standing;
    const char* reason;
};

// Every module type. A new one fails the sweep until it has a line here.
const std::map<ModuleType, Row>& standings() {
    constexpr auto in = Standing::OptedIn;
    constexpr auto never = Standing::Never;
    static const std::map<ModuleType, Row> rows{
        {ModuleType::Noise, {in, ""}},
        {ModuleType::Distortion, {in, ""}},
        {ModuleType::Delay, {in, ""}},
        {ModuleType::Chorus, {in, ""}},
        {ModuleType::Phaser, {in, ""}},
        {ModuleType::Flanger, {in, ""}},
        {ModuleType::Oscillator, {in, ""}},
        {ModuleType::Filter, {in, ""}},
        {ModuleType::VCA, {in, ""}},
        {ModuleType::ADSR, {in, ""}},
        {ModuleType::LFO, {in, ""}},
        {ModuleType::Reverb, {in, ""}},
        {ModuleType::Compressor, {in, ""}},
        {ModuleType::Limiter, {in, ""}},
        {ModuleType::Gate, {in, ""}},
        {ModuleType::ParametricEQ, {in, ""}},
        {ModuleType::VoiceMixer, {never, "its one knob is a level"}},
        {ModuleType::Bitcrusher, {in, ""}},
        {ModuleType::PitchShifter, {in, ""}},
        {ModuleType::RingModulator, {in, ""}},
        {ModuleType::Math, {in, ""}},
        {ModuleType::Sampler, {in, ""}},
        {ModuleType::DrumKit, {in, ""}},
        {ModuleType::Wavetable, {in, ""}},
        {ModuleType::SampleHold, {in, ""}},
        {ModuleType::EnvelopeFollower, {in, ""}},
        {ModuleType::Comparator, {in, ""}},
        {ModuleType::Pluck, {in, ""}},
        {ModuleType::Mallet, {in, ""}},
        {ModuleType::MultibandCompressor, {in, ""}},
        {ModuleType::HostedPlugin, {in, ""}},
        {ModuleType::MacroSnapshots, {in, ""}},
        {ModuleType::Attenuverter, {never, "one cable's amount, not a module on the canvas"}},
        {ModuleType::MacroControl, {never, "a bank of knobs that drives other modules"}},
        {ModuleType::MacroInlet, {never, "a macro's jack"}},
        {ModuleType::MacroOutlet, {never, "a macro's jack"}},
        {ModuleType::MacroMidiInlet, {never, "a macro's jack"}},
        {ModuleType::MacroMidiOutlet, {never, "a macro's jack"}},
        {ModuleType::TimelineMidiSource, {never, "plays a track"}},
        {ModuleType::TimelineAudioSource, {never, "plays a track"}},
        {ModuleType::RecordTap, {never, "records a take"}},
        {ModuleType::AudioInput, {never, "the device's input"}},
        {ModuleType::ExternalMidi, {never, "the device's input"}},
        {ModuleType::Hardware, {never, "an external synth holds the sound"}},
        {ModuleType::PolyMidi, {never, "turns notes into CV"}},
        {ModuleType::MidiCc, {never, "follows one controller"}},
        {ModuleType::MidiKeyboard, {never, "keys to play"}},
        {ModuleType::Master, {never, "the mixer's"}},
        {ModuleType::ChannelStrip, {never, "the mixer's"}},
        {ModuleType::Sequencer, {never, "its steps are a pattern"}},
        {ModuleType::PolySequencer, {never, "its steps are a pattern"}},
        {ModuleType::DrumSequencer, {never, "its steps are a pattern"}},
    };
    return rows;
}

const std::map<juce::String, std::array<int, 3>> kPinnedChannels{
    {"Noise", {10, 11, 12}},
    {"Distortion", {6, 7, 8}},
    {"Delay", {7, 8, 9}},
    {"Chorus", {9, 10, 11}},
    {"Phaser", {9, 10, 11}},
    {"Flanger", {9, 10, 11}},
    {"Filter", {39, 40, 41}},
    {"Oscillator", {31, 32, 33}},
    {"Wavetable", {33, 34, 35}},
    {"VCA", {25, 26, 27}},
    {"ADSR", {16, 17, 18}},
    {"Amp Env", {16, 17, 18}},
    {"Filter Env", {16, 17, 18}},
    {"Hosted Plugin", {64, 65, 66}},
    {"Macro Snapshots", {0, 1, 2}},
    {"Reverb", {10, 11, 12}},
    {"Compressor", {12, 13, 14}},
    {"Limiter", {7, 8, 9}},
    {"Gate", {12, 13, 14}},
    {"Bitcrusher", {8, 9, 10}},
    {"Pitch Shifter", {10, 11, 12}},
    {"Ring Modulator", {7, 8, 9}},
    {"Multiband Compressor", {14, 15, 16}},
    {"Parametric EQ", {93, 94, 95}},
    {"Math", {5, 6, 7}},
    {"Comparator", {2, 3, 4}},
    {"Sample & Hold", {7, 8, 9}},
    {"Envelope Follower", {4, 5, 6}},
    {"LFO", {11, 12, 13}},
    {"Sampler", {24, 25, 26}},
    {"Pluck", {12, 13, 14}},
    {"Mallet", {11, 12, 13}},
    {"Drum Kit", {57, 58, 59}},
};

// The first of the eight Pitch channels a module has only for its snapshots.
const std::map<juce::String, int> kPinnedPitch{
    {"Noise", 13}, {"VCA", 28}, {"ADSR", 19}, {"Amp Env", 19}, {"Filter Env", 19}};

int addedPitchOf(const juce::String& type) { return kPinnedPitch.contains(type) ? kPinnedPitch.at(type) : -1; }

// The Parametric EQ's 24 bands: four classic ones among the settings, then the later ones, then what was added to all.
juce::StringArray eqParams() {
    juce::StringArray ids{"bypassed", "dualIO"};
    const auto bands = [&ids](int first, int last, const juce::StringArray& names) {
        for (int band = first; band <= last; ++band)
            for (const auto& name : names)
                ids.add("band" + juce::String(band) + name);
    };
    bands(1, 4, {"On", "Freq", "Gain", "Q"});
    ids.addArray({"outputGain", "muted", "mix", "pan"});
    bands(5, 24, {"On", "Freq", "Gain", "Q"});
    bands(1, 24, {"Type", "Slope"});
    bands(1, 24,
          {"Dyn", "Start", "Thresh", "Ratio", "Attack", "Release", "When", "Listen", "ListenRange", "KeyFreq", "KeyQ"});
    return ids;
}

juce::StringArray drumKitParams() {
    juce::StringArray ids{"bypassed",    "dualIO",         "kickLevel",      "kickTune",     "kickDecay",
                          "snareLevel",  "snareTune",      "snareDecay",     "clapLevel",    "clapTune",
                          "clapDecay",   "hatLevel",       "hatTune",        "closedDecay",  "openDecay",
                          "tomLevel",    "tomTune",        "tomDecay",       "cymbalLevel",  "cymbalTune",
                          "cymbalDecay", "cowbellLevel",   "cowbellTune",    "cowbellDecay", "level",
                          "muted",       "kickRecorded",   "snareRecorded",  "clapRecorded", "hatRecorded",
                          "tomRecorded", "cymbalRecorded", "cowbellRecorded"};
    for (int pad = 1; pad <= 32; ++pad)
        for (const char* name : {"Level", "Tune", "Decay", "Start"})
            ids.add("pad" + juce::String(pad) + name);
    ids.addArray({"followSongKey", "clipDensity", "clipVariation"});
    return ids;
}

// Position is identity for a host, a MIDI map and any positional lookup: the Snap parameters come last.
const std::map<juce::String, juce::StringArray> kPinnedParams{
    {"Noise", {"bypassed", "noiseType", "color", "level", "poly", "muted"}},
    {"Distortion", {"bypassed", "dualIO", "drive", "mix", "type", "oversampling", "outputLevel", "muted", "pan"}},
    {"Delay",
     {"bypassed", "dualIO", "time", "feedback", "mix", "tempoSync", "timeDiv", "pingPong", "outputLevel", "muted",
      "pan"}},
    {"Chorus",
     {"bypassed", "dualIO", "rate", "depth", "centreDelay", "feedback", "mix", "outputLevel", "muted", "pan"}},
    {"Phaser", {"bypassed", "dualIO", "rate", "depth", "centreFreq", "feedback", "mix", "outputLevel", "muted", "pan"}},
    {"Flanger",
     {"bypassed", "dualIO", "rate", "depth", "centreDelay", "feedback", "mix", "outputLevel", "muted", "pan"}},
    {"Oscillator", {"bypassed", "dualIO",      "waveform", "octave",        "coarse",     "fine",       "level",
                    "poly",     "unison",      "detune",   "pan",           "pulseWidth", "glide",      "muted",
                    "phase",    "randomPhase", "blend",    "width",         "glideMode",  "glideCurve", "legato",
                    "rateMode", "fixedRate",   "songKey",  "followSongKey", "scaleRoot",  "scale",      "scaleNotes"}},
    {"Wavetable", {"bypassed",    "dualIO",  "table",         "position",   "octave",        "coarse",     "fine",
                   "level",       "poly",    "unison",        "detune",     "warp",          "warpAmount", "phase",
                   "randomPhase", "spread",  "width",         "blend",      "stack",         "subLevel",   "subOctave",
                   "subShape",    "pan",     "syncMode",      "importMode", "interpolation", "muted",      "fmAmount",
                   "fmRatio",     "songKey", "followSongKey", "scaleRoot",  "scale",         "scaleNotes"}},
    {"Filter",
     {"bypassed", "dualIO", "cutoff",  "resonance",     "drive",       "filterType", "poly",   "keyTrack", "morphX",
      "morphY",   "shift",  "depth",   "resonanceMode", "outputLevel", "muted",      "mix",    "pan",      "morphZ",
      "morph3d",  "morph4", "morph4d", "morph5",        "morph5d",     "morph6",     "morph6d"}},
    {"VCA", {"bypassed", "dualIO", "gain", "poly", "muted"}},
    {"ADSR",
     {"bypassed", "attack", "decay", "sustain", "release", "hold", "attackCurve", "decayCurve", "releaseCurve",
      "tempoSync", "attackDiv", "holdDiv", "decayDiv", "releaseDiv", "gateThreshold", "poly", "velocity", "muted",
      "legato"}},
    {"Reverb",
     {"bypassed", "dualIO", "roomSize", "damping", "width", "mix", "preDelay", "outputLevel", "muted", "pan"}},
    {"Compressor",
     {"bypassed", "dualIO", "threshold", "ratio", "attack", "release", "makeupGain", "knee", "muted", "mix", "pan"}},
    {"Limiter", {"bypassed", "dualIO", "threshold", "release", "inputGain", "ceiling", "muted", "pan"}},
    {"Gate",
     {"bypassed", "dualIO", "threshold", "attack", "hold", "release", "range", "outputLevel", "muted", "mix", "pan"}},
    {"Bitcrusher", {"bypassed", "dualIO", "rate", "depth", "mix", "dither", "outputLevel", "muted", "pan"}},
    {"Pitch Shifter",
     {"bypassed", "dualIO", "shiftMode", "pitch", "fine", "shiftHz", "window", "feedback", "mix", "outputLevel",
      "muted", "pan"}},
    {"Ring Modulator",
     {"bypassed", "dualIO", "drive", "mix", "character", "oversampling", "outputLevel", "muted", "pan"}},
    {"Multiband Compressor",
     {"bypassed", "dualIO", "depth", "time", "threshold", "upward", "downward", "lowSplit", "highSplit", "lowGain",
      "midGain", "highGain", "outputLevel", "muted", "pan"}},
    {"Math", {"bypassed", "clip", "muted"}},
    {"Comparator", {"bypassed", "trigThreshold", "muted"}},
    {"Sample & Hold",
     {"bypassed", "source", "holdMode", "clock", "trigThreshold", "rate", "slew", "level", "offset", "muted"}},
    {"Envelope Follower", {"bypassed", "attack", "release", "sensitivity", "detection", "muted"}},
    {"LFO", {"bypassed", "shape",   "mode",   "bipolar", "rateHz", "rateSync", "retrig", "level",
             "glide",    "phase",   "fadeIn", "morphX",  "morphY", "muted",    "morphZ", "morph3d",
             "morph4",   "morph4d", "morph5", "morph5d", "morph6", "morph6d"}},
    {"Sampler",
     {"bypassed",     "dualIO",  "playMode",      "pitch",     "rootNote",     "loop",      "start", "grainSize",
      "density",      "spray",   "level",         "end",       "fine",         "reverse",   "muted", "attack",
      "release",      "tone",    "feel",          "voices",    "releaseSound", "glide",     "mono",  "pitchSpread",
      "stereoSpread", "scan",    "grainShape",    "chords",    "unison",       "detune",    "blend", "width",
      "sampleGlide",  "songKey", "followSongKey", "scaleRoot", "scale",        "scaleNotes"}},
    {"Pluck", {"bypassed",     "dualIO",       "tune",          "fine",      "decay",   "decayTrack", "brightness",
               "pickPosition", "pickHardness", "body",          "stiffness", "release", "velBright",  "level",
               "muted",        "songKey",      "followSongKey", "scaleRoot", "scale",   "scaleNotes"}},
    {"Mallet", {"bypassed",   "dualIO",   "material",      "tune",      "fine",    "decay",     "damping",
                "brightness", "hardness", "resonator",     "tremolo",   "release", "velBright", "level",
                "muted",      "songKey",  "followSongKey", "scaleRoot", "scale",   "scaleNotes"}},
    {"Parametric EQ", eqParams()},
    {"Drum Kit", drumKitParams()},
    {"Hosted Plugin", {"bypassed", "dualIO", "muted"}}};

std::unique_ptr<ModuleBase> makeModule(const juce::String& type) {
    auto processor = synth::AIStateMapper::createModule(type);
    auto* module = dynamic_cast<ModuleBase*>(processor.get());
    if (module != nullptr)
        processor.release();
    return std::unique_ptr<ModuleBase>(module);
}

void addOneSnapshot(ModuleBase& module) { module.getSnapshots()->setList({module.getSnapshots()->capture("One")}); }

} // namespace

TEST(SnapshotPortTest, EveryModuleTypeHasAStanding) {
    int optedIn = 0;
    for (const auto& type : synth::AIStateMapper::moduleFactoryTypeNames()) {
        SCOPED_TRACE(type);
        const auto module = makeModule(type);
        if (module == nullptr)
            continue; // the graph's own audio endpoints
        const auto found = standings().find(module->getModuleType());
        ASSERT_NE(found, standings().end()) << "decide whether this module gets snapshots and add its line";
        const bool in = found->second.standing == Standing::OptedIn;
        optedIn += in ? 1 : 0;
        EXPECT_EQ(module->getSnapshots() != nullptr, in) << found->second.reason;
        EXPECT_EQ(synth::snapshotChannelsFor(module->getModuleType()).has_value(), in);
        EXPECT_EQ(kPinnedChannels.contains(type), in);
    }
    EXPECT_EQ(optedIn, (int)kPinnedChannels.size());
}

TEST(SnapshotPortTest, SnapParametersComeAfterEveryOther) {
    for (const auto& [type, ids] : kPinnedParams) {
        SCOPED_TRACE(type);
        const auto module = makeModule(type);
        auto expected = ids;
        expected.addArray({"snapX", "snapY", "snapZ", "snap3D"});
        juce::StringArray actual;
        for (auto* p : module->getParameters())
            actual.add(dynamic_cast<juce::RangedAudioParameter*>(p)->paramID);
        EXPECT_EQ(actual.joinIntoString(" "), expected.joinIntoString(" "));
    }
}

TEST(SnapshotPortTest, SnapChannelsArePinnedAboveEveryOther) {
    for (const auto& [type, channels] : kPinnedChannels) {
        SCOPED_TRACE(type);
        const auto module = makeModule(type);
        const int pitch = addedPitchOf(type);
        EXPECT_EQ(module->getTotalNumInputChannels(), pitch >= 0 ? pitch + 8 : channels[2] + 1);
        EXPECT_TRUE(pitch < 0 || pitch > channels[2]);
        EXPECT_EQ(module->getSnapshots()->addedPitchChannel(), pitch);
        EXPECT_GE(channels[0], module->getTotalNumOutputChannels()) << "an output would write over the CV";
        for (int a = 0; a < 3; ++a)
            EXPECT_EQ(module->getSnapshots()->channelFor(a), channels[(size_t)a]);
    }
}

// The four port overrides each have to ask for the Snap jacks; this is what fails when one forgets.
TEST(SnapshotPortTest, SnapJacksShowOnlyWhileSnapshotsAreStored) {
    for (const auto& [type, channels] : kPinnedChannels) {
        SCOPED_TRACE(type);
        const auto module = makeModule(type);
        const int jacks = module->getVisibleInputPortCount();
        const auto targets = module->getModulationTargets().size();
        juce::StringArray labels;
        for (int j = 0; j < jacks; ++j)
            labels.add(module->getInputPortLabel(j));
        for (const int ch : channels) {
            EXPECT_TRUE(module->isReservedInputChannel(ch));
            EXPECT_FALSE(module->mapInputChannel(ch).isPolyGroupHead &&
                         module->mapInputChannel(ch).visibleJackIndex < jacks);
        }
        for (int v = 0; addedPitchOf(type) >= 0 && v < 8; ++v)
            EXPECT_TRUE(module->isReservedInputChannel(addedPitchOf(type) + v));
        for (const char* id : {"snapX", "snapY", "snapZ", "snap3D"})
            EXPECT_FALSE(module->isParameterExposed(id)) << id;

        addOneSnapshot(*module);
        const int pitch = addedPitchOf(type);
        ASSERT_EQ(module->getVisibleInputPortCount(), jacks + 3 + (pitch >= 0 ? 1 : 0));
        for (int v = 0; pitch >= 0 && v < 8; ++v) {
            const auto port = module->mapInputChannel(pitch + v);
            EXPECT_FALSE(module->isReservedInputChannel(pitch + v));
            EXPECT_EQ(port.visibleJackIndex, jacks + 3);
            EXPECT_EQ(port.role, PortRole::Pitch);
            EXPECT_EQ(port.isPolyGroupHead, v == 0);
            EXPECT_EQ(port.polyVoiceSpan, v == 0 ? 8 : 1);
            EXPECT_EQ(module->getInputPortLabel(jacks + 3), "Pitch");
        }
        for (int j = 0; j < jacks; ++j)
            EXPECT_EQ(module->getInputPortLabel(j), labels[j]) << "an existing jack moved";
        const auto now = module->getModulationTargets();
        ASSERT_EQ(now.size(), targets + 3);
        for (int a = 0; a < 3; ++a) {
            const auto axis = (size_t)a;
            const auto port = module->mapInputChannel(channels[axis]);
            EXPECT_FALSE(module->isReservedInputChannel(channels[axis]));
            EXPECT_EQ(port.visibleJackIndex, jacks + a);
            EXPECT_EQ(port.role, PortRole::ModCV);
            EXPECT_TRUE(port.isPolyGroupHead);
            EXPECT_EQ(module->getInputPortLabel(jacks + a), juce::StringArray({"Snap X", "Snap Y", "Snap Z"})[a]);
            EXPECT_EQ(now[targets + axis].channelIndex, channels[axis]);
            EXPECT_EQ(now[targets + axis].paramId, juce::String(synth::kSnapParamIds[a]));
            EXPECT_TRUE(module->isAutoPromotableModTarget(channels[axis]));
        }
        for (const char* id : {"snapX", "snapY", "snapZ", "snap3D"})
            EXPECT_TRUE(module->isParameterExposed(id)) << id;

        module->getSnapshots()->setList({});
        EXPECT_EQ(module->getVisibleInputPortCount(), jacks);
        EXPECT_EQ(module->getModulationTargets().size(), targets);
    }
}

TEST(SnapshotPortTest, AModuleWithoutSnapshotsSavesNothingNew) {
    for (const auto& [type, ids] : kPinnedParams) {
        SCOPED_TRACE(type);
        juce::AudioProcessorGraph graph;
        auto node = graph.addNode(makeModule(type));
        const auto json = synth::AIStateMapper::nodeToJSON(*node);
        EXPECT_FALSE(juce::JSON::toString(json).containsIgnoreCase("snap"));
        const auto* params = json.getProperty("params", {}).getDynamicObject();
        ASSERT_NE(params, nullptr);
        for (const auto& id : ids)
            if (id != "bypassed" && id != "muted" && id != "dualIO" && id != "scaleNotes") // each has rules of its own
                EXPECT_TRUE(params->hasProperty(id)) << id;
        juce::MemoryBlock state;
        node->getProcessor()->getStateInformation(state);
        EXPECT_FALSE(state.toString().containsIgnoreCase("snap"));

        // Storing one and taking it away again leaves the very same text.
        auto& module = dynamic_cast<ModuleBase&>(*node->getProcessor());
        addOneSnapshot(module);
        EXPECT_TRUE(juce::JSON::toString(synth::AIStateMapper::nodeToJSON(*node)).contains("\"snapshots\""));
        module.getSnapshots()->setList({});
        EXPECT_EQ(juce::JSON::toString(synth::AIStateMapper::nodeToJSON(*node)), juce::JSON::toString(json));
    }
}

// An EQ band's On switch also claims its slot, and a Drum Kit group knob writes the pads, which are stored themselves.
bool neverOfType(const juce::String& type, const juce::String& id) {
    if (type == "Parametric EQ")
        return id.startsWith("band") && id.endsWith("On");
    return type == "Drum Kit" && !id.startsWith("pad") && id != "followSongKey" && !id.startsWith("clip");
}

TEST(SnapshotPortTest, WhatNeverBlendsIsNotStored) {
    const juce::StringArray never{"bypassed", "muted",  "level",        "outputLevel",
                                  "poly",     "dualIO", "oversampling", "importMode"};
    for (const auto& [type, ids] : kPinnedParams) {
        SCOPED_TRACE(type);
        const auto module = makeModule(type);
        juce::StringArray stored, expected;
        for (const auto& snapshots = *module->getSnapshots(); const auto* p : snapshots.params())
            stored.add(p->paramID);
        for (const auto& id : ids)
            if (!never.contains(id) && !neverOfType(type, id))
                expected.add(id);
        EXPECT_EQ(stored.joinIntoString(" "), expected.joinIntoString(" "));
    }
}

// An input-only channel is its source's own buffer (JUCE copies one only below the output count), so a module that
// writes there changes what every other module on that cable reads.
TEST(SnapshotPortTest, NoModuleWritesIntoAnInputOnlyChannel) {
    constexpr int kBlock = 64;
    for (const auto& [type, channels] : kPinnedChannels) {
        if (type == "Hosted Plugin" || type == "Macro Snapshots")
            continue; // no instance to play, and no audio
        for (const char* state : {"", "muted", "bypassed"}) {
            SCOPED_TRACE(type + " " + state);
            const auto module = makeModule(type);
            module->prepareToPlay(44100.0, kBlock);
            module->setMuted(juce::String(state) == "muted");
            module->setBypassed(juce::String(state) == "bypassed");
            juce::AudioBuffer<float> buffer(
                juce::jmax(module->getTotalNumInputChannels(), module->getTotalNumOutputChannels()), kBlock);
            juce::MidiBuffer midi;
            for (int k = 0; k < 40; ++k) {
                for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                    juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 0.25f, kBlock);
                module->processBlock(buffer, midi);
            }
            for (int ch = module->getTotalNumOutputChannels(); ch < buffer.getNumChannels(); ++ch)
                EXPECT_EQ(buffer.findMinMax(ch, 0, kBlock), juce::Range<float>(0.25f, 0.25f)) << ch;
        }
    }
}
