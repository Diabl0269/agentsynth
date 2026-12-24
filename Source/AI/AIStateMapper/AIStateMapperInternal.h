#pragma once

// Shared internal helpers for the AIStateMapper translation units (AIStateMapper.cpp,
// AIStateMapperValidation.cpp, AIStateMapperSnapshots.cpp, AIStateMapperSchema.cpp). Everything
// here is an implementation detail of the split, not part of the public AIStateMapper API — never
// included from outside this directory. The class itself is declared in AIStateMapper.h.

#include "../../Modules/CardLayout.h"
#include "AIStateMapper.h"

#include "../../Modules/ADSRModule.h"
#include "../../Modules/AttenuverterModule.h"
#include "../../Modules/AudioInputModule.h"
#include "../../Modules/ChannelStripModule.h"
#include "../../Modules/ExternalMidiModule.h"
#include "../../Modules/FX/ChorusModule.h"

#include "../../Modules/ComparatorModule.h"
#include "../../Modules/DrumKit/DrumKitModule.h"
#include "../../Modules/EnvelopeFollowerModule.h"
#include "../../Modules/FX/BitcrusherModule.h"
#include "../../Modules/FX/CompressorModule.h"
#include "../../Modules/FX/DelayModule.h"
#include "../../Modules/FX/DistortionModule.h"
#include "../../Modules/FX/FlangerModule.h"
#include "../../Modules/FX/GateModule.h"
#include "../../Modules/FX/LimiterModule.h"
#include "../../Modules/FX/MultibandCompressorModule.h"
#include "../../Modules/FX/ParametricEQModule.h"
#include "../../Modules/FX/PhaserModule.h"
#include "../../Modules/FX/PitchShifterModule.h"
#include "../../Modules/FX/ReverbModule.h"
#include "../../Modules/FX/RingModulatorModule.h"
#include "../../Modules/FilterModule.h"
#include "../../Modules/LFOModule.h"
#include "../../Modules/MacroControlModule.h"
#include "../../Modules/MacroInletModule.h"
#include "../../Modules/MacroMidiInletModule.h"
#include "../../Modules/MacroMidiOutletModule.h"
#include "../../Modules/MacroOutletModule.h"
#include "../../Modules/Mallet/MalletModule.h"
#include "../../Modules/MasterModule.h"
#include "../../Modules/MathModule.h"
#include "../../Modules/MidiCcModule.h"
#include "../../Modules/MidiKeyboardModule.h"
#include "../../Modules/ModuleBase.h"
#include "../../Modules/NoiseModule.h"
#include "../../Modules/OscillatorModule.h"
#include "../../Modules/Pluck/PluckModule.h"
#include "../../Modules/PolyMidiModule.h"
#include "../../Modules/PolySequencerModule.h"
#include "../../Modules/RecordTapModule.h"
#include "../../Modules/SampleHoldModule.h"
#include "../../Modules/SamplerModule.h"
#include "../../Modules/SequencerModule.h"
#include "../../Modules/TimelineAudioSourceModule.h"
#include "../../Modules/TimelineMidiSourceModule.h"
#include "../../Modules/VCAModule.h"
#include "../../Modules/VoiceMixerModule.h"
#include "../../Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include "../../Plugin/Hosting/HostedPluginModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include <cmath>
#include <functional> // For std::function
#include <limits>
#include <map>
#include <optional>
#include <set>
#include <unordered_map> // For the factory map

namespace synth {
namespace detail {

typedef juce::AudioProcessorGraph::AudioGraphIOProcessor AudioGraphIOProcessor;

/** True for a source whose cable into a modulation jack is never wrapped in a new attenuverter on load. */
inline bool isModulationPassThrough(juce::AudioProcessor* source) {
    return dynamic_cast<AttenuverterModule*>(source) != nullptr || dynamic_cast<MacroInletModule*>(source) != nullptr ||
           dynamic_cast<MacroOutletModule*>(source) != nullptr;
}

using ModuleFactoryFunc = std::function<std::unique_ptr<juce::AudioProcessor>()>;

// Factory map for module creation
inline const std::unordered_map<juce::String, ModuleFactoryFunc>& moduleFactory() {
    static const std::unordered_map<juce::String, ModuleFactoryFunc> factory = {
        // A real module, not the graph's audioInputNode — same factory key and same display name, so
        // every patch already saved with an "Audio Input" node loads onto the module unchanged.
        {"Audio Input", []() { return std::make_unique<AudioInputModule>(); }},
        {"Audio Output",
         []() { return std::make_unique<AudioGraphIOProcessor>(AudioGraphIOProcessor::audioOutputNode); }},
        {"Midi Input", []() { return std::make_unique<AudioGraphIOProcessor>(AudioGraphIOProcessor::midiInputNode); }},
        {"Oscillator", []() { return std::make_unique<OscillatorModule>(); }},
        {"Filter", []() { return std::make_unique<FilterModule>(); }},
        {"VCA", []() { return std::make_unique<VCAModule>(); }},
        {"ADSR", []() { return std::make_unique<ADSRModule>("ADSR"); }}, // ADSR constructor for generic case
        {"Sequencer", []() { return std::make_unique<SequencerModule>(); }},
        {"LFO", []() { return std::make_unique<LFOModule>(); }},
        {"Distortion", []() { return std::make_unique<DistortionModule>(); }},
        {"Delay", []() { return std::make_unique<DelayModule>(); }},
        {"Reverb", []() { return std::make_unique<ReverbModule>(); }},
        {"MIDI Keyboard", []() { return std::make_unique<MidiKeyboardModule>(); }},
        {"Amp Env", []() { return std::make_unique<ADSRModule>("Amp Env"); }},
        {"Filter Env", []() { return std::make_unique<ADSRModule>("Filter Env"); }},
        {"Poly MIDI", []() { return std::make_unique<PolyMidiModule>(); }},
        {"Poly Sequencer", []() { return std::make_unique<PolySequencerModule>(); }},
        {"Attenuverter", []() { return std::make_unique<AttenuverterModule>(); }},
        {"Mod Slot", []() { return std::make_unique<AttenuverterModule>(); }},
        {"Chorus", []() { return std::make_unique<ChorusModule>(); }},
        {"Phaser", []() { return std::make_unique<PhaserModule>(); }},
        {"Compressor", []() { return std::make_unique<CompressorModule>(); }},
        {"Flanger", []() { return std::make_unique<FlangerModule>(); }},
        {"Limiter", []() { return std::make_unique<LimiterModule>(); }},
        {"Gate", []() { return std::make_unique<GateModule>(); }},
        {"Multiband Compressor", []() { return std::make_unique<MultibandCompressorModule>(); }},
        {"Parametric EQ", []() { return std::make_unique<ParametricEQModule>(); }},
        {"Voice Mixer", []() { return std::make_unique<VoiceMixerModule>(); }},
        {"Bitcrusher", []() { return std::make_unique<BitcrusherModule>(); }},
        {"Pitch Shifter", []() { return std::make_unique<PitchShifterModule>(); }},
        {"Ring Modulator", []() { return std::make_unique<RingModulatorModule>(); }},
        {"Noise", []() { return std::make_unique<NoiseModule>(); }},
        {"Envelope Follower", []() { return std::make_unique<EnvelopeFollowerModule>(); }},
        {"Math", []() { return std::make_unique<MathModule>(); }},
        {"Macros", []() { return std::make_unique<MacroControlModule>(); }},
        {"Sample & Hold", []() { return std::make_unique<SampleHoldModule>(); }},
        {"Comparator", []() { return std::make_unique<ComparatorModule>(); }},
        {"MIDI CC", []() { return std::make_unique<MidiCcModule>(); }},
        {"Sampler", []() { return std::make_unique<SamplerModule>(); }},
        {"Drum Kit", []() { return std::make_unique<DrumKitModule>(); }},
        {"Pluck", []() { return std::make_unique<PluckModule>(); }},
        {"Mallet", []() { return std::make_unique<MalletModule>(); }},
        {"Wavetable", []() { return std::make_unique<WavetableOscillatorModule>(); }},
        {"External MIDI", []() { return std::make_unique<ExternalMidiModule>(); }},
        // A third-party VST3/AU plugin as a module. In the factory so our own saves reload it (the
        // node comes back as a placeholder and re-loads its plugin asynchronously);
        // kNonAuthorableModuleTypes below keeps it away from the model.
        {"Hosted Plugin", []() { return std::make_unique<HostedPluginModule>(); }},
        // In the factory (rather than constructed ad hoc by the add-track flow) purely so our own
        // saves round-trip it; kNonAuthorableModuleTypes below keeps it away from the model.
        {"Track In", []() { return std::make_unique<TimelineMidiSourceModule>(); }},
        // In the factory so our own saves round-trip a patch that has one; kNonAuthorableModuleTypes
        // below keeps it away from the model.
        {"Rec Tap", []() { return std::make_unique<RecordTapModule>(); }},
        // In the factory so our own saves round-trip a patch that has one; kNonAuthorableModuleTypes
        // below keeps it away from the model.
        {"Track Audio", []() { return std::make_unique<TimelineAudioSourceModule>(); }},
        // A Macro's audio/CV inlet/outlet jacks (Macro I/O). In the factory so our own saves
        // round-trip a patch that has one; kNonAuthorableModuleTypes below keeps them away from the
        // model — see docs/macros/macros.md#ai-authorability.
        {"Macro In", []() { return std::make_unique<MacroInletModule>(); }},
        {"Macro Out", []() { return std::make_unique<MacroOutletModule>(); }},
        // A Macro's MIDI inlet/outlet jacks — a separate type from the audio/CV pair above (see
        // MacroMidiInletModule's class comment for why), same reason for being in the factory.
        {"Macro MIDI In", []() { return std::make_unique<MacroMidiInletModule>(); }},
        {"Macro MIDI Out", []() { return std::make_unique<MacroMidiOutletModule>(); }},
        // The mixer's channel strip and mix bus (docs/mixer/mixer.md#node-types). In the factory so our own
        // saves round-trip a patch that has them; kNonAuthorableModuleTypes below keeps them away from
        // the model — see docs/mixer/mixer.md#ai-authorability.
        {"Channel Strip", []() { return std::make_unique<ChannelStripModule>(); }},
        {"Master", []() { return std::make_unique<MasterModule>(); }},
    };
    return factory;
}

// The module types a model may never author, as an explicit set with a reason recorded against
// each entry — not a chain of equality tests, which said nothing about why a name was on it.
//
// Registering a module in moduleFactory above makes it model-authorable BY DEFAULT. That default
// is right for an ordinary DSP module and wrong for anything that names an external resource or
// carries privileged state (a hosted plugin binary, a timeline feed, a file path): such a module
// belongs in this set at the moment it is registered. The exact resulting allowlist is pinned by
// AIStateMapperTest.AuthorableModuleTypesGolden, so either kind of addition fails the build until
// the choice is made deliberately.
inline const std::set<juce::String> kNonAuthorableModuleTypes = {
    // Attenuverters are an implementation detail of the `modulations` array — applyJSONToGraph
    // creates them itself — so exposing them would invite the model to hand-build modulation
    // chains that the mod matrix then can't read back.
    "Attenuverter",
    // The same AttenuverterModule, registered under the name the modulation UI uses for it.
    "Mod Slot",
    // The timeline feed. A Track In node's only meaningful state is the identity of the timeline
    // track bound to it, which lives OUTSIDE the patch — so a model authoring one either creates a
    // node that plays nothing, or (worse) one that latches onto a track the user owns. The
    // timeline's own add-track flow is the only thing that may create these -- reached from the
    // menu, or from a timelineOps addInstrumentTrack op through the same build, which binds only
    // the Track In it creates.
    "Track In",
    // The audio-take tap. It names a FILE PATH on disk — a model that could author one could aim
    // a recording anywhere the app can write, which is the same class of authority the Sampler's
    // `"state"` file path is denied on the untrusted path. The record flow is the only thing that
    // may create these.
    "Rec Tap",
    // The audio-track player. Same authority argument as Rec Tap from the other direction: a Track
    // Audio node plays whatever clips the track bound to it names, so a model authoring one and
    // latching it onto a track would be choosing what gets read off disk and rendered. The
    // timeline's own add-track flow is the only thing that may create these.
    "Track Audio",
    // A hosted third-party plugin. The strongest case on this list: the node's `"state"` carries
    // the plugin's own opaque byte blob, which is handed verbatim to
    // AudioPluginInstance::setStateInformation — i.e. straight into third-party code that will
    // parse it however it likes. Its identity also selects WHICH binary the host loads. Neither may
    // ever be chosen by a model, so the type is refused outright on the untrusted path
    // (PatchValidationError::InternalModuleNotAllowed) rather than sanitised. Only the app's own
    // load UX may create one.
    "Hosted Plugin",
    // A Macro's audio/CV inlet/outlet jack (Macro I/O; docs/macros/macros.md#ai-authorability). Membership of
    // the macro it belongs to is keyed by node uuid, and a provider-supplied uuid is ignored
    // (adoptUuidIfTrusted) — so a model-authored one could never resolve to a real macro's port
    // list even if it were let through. The macro's own port-creation flow is the only thing that
    // may create these.
    "Macro In",
    "Macro Out",
    // A Macro's MIDI inlet/outlet jack. Same reasoning as "Macro In"/"Macro Out" — see
    // MacroMidiInletModule's class comment for why it is a separate type at all.
    "Macro MIDI In",
    "Macro MIDI Out",
    // The mixer's channel strip (docs/mixer/mixer.md#ai-authorability). A strip's meaning is the channel the app built
    // around it — its shape, its place at the end of a chain, the track it may be linked to — and
    // its solo flag rides in trusted extra state. "The AI can build a channel" is an app-side
    // action the model invokes, never a patch node it writes directly.
    "Channel Strip",
    // The mix bus. A singleton spliced in front of the output by the app (synth::ensureMasterNode);
    // a model-authored second Master would split the mix and defeat the solo gate on Direct.
    "Master",
};

inline bool isInternalOnlyModule(const juce::String& typeName) { return kNonAuthorableModuleTypes.count(typeName) > 0; }

// A parameter the module keeps but offers on no surface (ModuleBase::isParameterExposed). The model never sees or
// sets one; a node's JSON leaves it out while it is at its default, and a trusted apply resets an absent one.
inline bool isUnexposedParam(juce::AudioProcessor& processor, const juce::String& paramId) {
    const auto* module = dynamic_cast<const ModuleBase*>(&processor);
    return module != nullptr && !module->isParameterExposed(paramId);
}

// The snapshots a trusted node carries, applied before its params: those are the values the snapshots rest at. A node
// without the key keeps what the live module has, unless `absentClears` (an undo snapshot says what it holds, not what
// changed). Returns the snapshots whose edits must be held off while the params are written, or null.
inline ModuleSnapshots* restoreSnapshots(juce::AudioProcessor* processor, const juce::DynamicObject* nodeObj,
                                         bool trusted, bool absentClears) {
    auto* snapshots = snapshotsOf(processor);
    if (snapshots == nullptr || !trusted || (!absentClears && !nodeObj->hasProperty(kSnapshotsNodeKey)))
        return nullptr;
    snapshots->fromVar(nodeObj->getProperty(kSnapshotsNodeKey));
    return snapshots;
}

// True for a cable a patch may not make: into a Snap channel of a module that has no snapshots (left over from a
// snippet whose snapshots were dropped, or a model's guess).
inline bool isHiddenSnapInput(juce::AudioProcessor* processor, int channel) {
    const auto* module = dynamic_cast<const ModuleBase*>(processor);
    return module != nullptr && module->isHiddenSnapChannel(channel);
}

// One of a Parametric EQ band's six parameters (bandNOn/Freq/Gain/Q/Type/Slope) while that band is off and every one
// of the six is at its default: nothing the band says is worth showing the model, and a patch that leaves it out
// leaves it exactly so. The model's compact view of a node (nodeToJSON's forModel) skips these.
inline bool isDisabledDefaultEqBandParam(juce::AudioProcessor& processor, const juce::String& paramId) {
    if (dynamic_cast<ParametricEQModule*>(&processor) == nullptr || !paramId.startsWith("band"))
        return false;
    const int band = paramId.substring(4).getIntValue();
    if (band < 1 || band > ParametricEQModule::kMaxBands)
        return false;
    const juce::String prefix = "band" + juce::String(band);
    if (!paramId.startsWith(prefix) || paramId.substring(prefix.length()).containsAnyOf("0123456789"))
        return false;
    int found = 0;
    for (auto* param : processor.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(param); r != nullptr && r->paramID.startsWith(prefix)) {
            const auto rest = r->paramID.substring(prefix.length());
            if (rest != "On" && rest != "Freq" && rest != "Gain" && rest != "Q" && rest != "Type" && rest != "Slope")
                continue;
            ++found;
            if (r->getValue() != r->getDefaultValue())
                return false;
        }
    return found == 6;
}

// The parameter as the model may see it, or null for one it never sees: the Drum Kit's per-pad parameters, which
// its group ids (kickLevel, closedDecay ...) write.
inline juce::RangedAudioParameter* modelVisibleParam(juce::AudioProcessor& processor,
                                                     juce::AudioProcessorParameter* param) {
    auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param);
    if (ranged != nullptr && dynamic_cast<DrumKitModule*>(&processor) != nullptr &&
        DrumKitModule::isPadParamId(ranged->paramID))
        return nullptr;
    if (ranged != nullptr && (isUnexposedParam(processor, ranged->paramID) || isSnapParamId(ranged->paramID)))
        return nullptr;
    return ranged;
}

// Whether a merge patch's "type" designates the module that already lives under that node id.
// Two namespaces meet here: the factory key graphToJSON writes, and the processor's display name.
// They differ for the ADSR aliases — an "Amp Env" node serializes as type "ADSR" — so comparing
// against only one of them makes an update-in-place silently fall through to "create a second
// node", which is the aliasing this predicate exists to prevent.
inline bool patchTypeMatchesProcessor(juce::AudioProcessor* processor, const juce::String& type) {
    return processor->getName() == type || AIStateMapper::getFactoryTypeName(processor) == type;
}

// Accepts only whole numbers representable as a uint32 (matches juce::AudioProcessorGraph::NodeID's
// underlying type). Rejects negatives, fractional values, and non-numeric JSON values outright —
// there is no legitimate node id that isn't one of these.
inline bool extractUnsignedInt(const juce::var& v, juce::uint32& out) {
    if (v.isInt() || v.isInt64()) {
        auto i = static_cast<juce::int64>(v);
        if (i < 0 || i > static_cast<juce::int64>(std::numeric_limits<juce::uint32>::max()))
            return false;
        out = static_cast<juce::uint32>(i);
        return true;
    }
    if (v.isDouble()) {
        double d = static_cast<double>(v);
        if (!std::isfinite(d) || d < 0.0 || d > static_cast<double>(std::numeric_limits<juce::uint32>::max()) ||
            d != std::floor(d))
            return false;
        out = static_cast<juce::uint32>(d);
        return true;
    }
    return false;
}

// Mirrors a node's "uuid" property into the processor itself (ModuleBase::setNodeUuid), so the
// AUDIO thread can read it without touching a juce::NamedValueSet or a juce::String. Called at
// every one of the three sites that writes the property — keep them paired, or a Track In node
// silently stops matching its timeline track. See the invariant on ModuleBase::setNodeUuid.
inline void mirrorUuidIntoProcessor(juce::AudioProcessorGraph::Node* node, const juce::String& uuid) {
    if (node == nullptr)
        return;
    if (auto* mb = dynamic_cast<ModuleBase*>(node->getProcessor()))
        mb->setNodeUuid(uuid);
}

// Copies a patch node's custom card title ("displayName") onto the live node.
//
// Applied on BOTH the trusted and untrusted paths, unlike "uuid" and "state" above, because it is
// display-only: it is never consulted for module-type resolution (that is "type"), for node
// identity ("uuid"), for parameter values, or for anything else semantic. The worst an untrusted
// patch can do with it is mislabel a card, which the user can see and rename. It IS length-capped,
// so a hostile patch cannot stuff a megabyte of text into a title and wedge the canvas paint.
//
// Blank or whitespace-only means "no custom title" — the card falls back to the auto-numbered name
// AudioEngine::updateModuleNames() maintains on the processor.
inline void applyDisplayNameToNode(juce::AudioProcessorGraph::Node* node, const juce::DynamicObject* nObj) {
    if (node == nullptr || nObj == nullptr || !nObj->hasProperty("displayName"))
        return;
    const auto name = nObj->getProperty("displayName").toString().trim();
    if (name.isEmpty()) {
        node->properties.remove("displayName");
        return;
    }
    node->properties.set("displayName", name.substring(0, synth::kMaxModuleDisplayNameChars));
}

// Copies a patch node's per-instance card layout ("cardLayout", kCardLayoutNodeProperty) onto the
// live node. TRUSTED PATH ONLY, like "uuid" and "state": a layout is display-only, but a hostile one
// could hide every control of an authorable module, and accepting one from a provider needs a
// validator (known paramIds, bounded sizes) that does not exist yet. Absent means "leave as is".
// The value is stored as a deep copy so a later edit of the incoming JSON never aliases the node.
inline void applyCardLayoutToNode(juce::AudioProcessorGraph::Node* node, const juce::DynamicObject* nObj,
                                  bool trusted) {
    if (!trusted || node == nullptr || nObj == nullptr)
        return;
    const auto& layout = nObj->getProperty(kCardLayoutNodeProperty);
    if (layout.isObject())
        node->properties.set(kCardLayoutNodeProperty, layout.clone());
}

// The snapshot-restore form: the snapshot is the whole truth, so a node whose snapshot carries no
// layout loses the one it has (undoing the first layout edit must clear it). Snapshots are the
// app's own graphToJSON output, hence always trusted.
inline void restoreCardLayoutOnNode(juce::AudioProcessorGraph::Node* node, const juce::DynamicObject* nObj) {
    if (node == nullptr || nObj == nullptr)
        return;
    const auto& layout = nObj->getProperty(kCardLayoutNodeProperty);
    if (layout.isObject())
        node->properties.set(kCardLayoutNodeProperty, layout.clone());
    else
        node->properties.remove(kCardLayoutNodeProperty);
}

// The module's own knob and fader style ("controlStyle", kControlStyleNodeProperty), copied like the card
// layout: trusted path only, absent means "leave as is".
inline void applyControlStyleToNode(juce::AudioProcessorGraph::Node* node, const juce::DynamicObject* nObj,
                                    bool trusted) {
    if (!trusted || node == nullptr || nObj == nullptr)
        return;
    const auto& style = nObj->getProperty(kControlStyleNodeProperty);
    if (style.isObject())
        node->properties.set(kControlStyleNodeProperty, style.clone());
}

// The snapshot-restore form: a snapshot without a style clears the one the node has.
inline void restoreControlStyleOnNode(juce::AudioProcessorGraph::Node* node, const juce::DynamicObject* nObj) {
    if (node == nullptr || nObj == nullptr)
        return;
    const auto& style = nObj->getProperty(kControlStyleNodeProperty);
    if (style.isObject())
        node->properties.set(kControlStyleNodeProperty, style.clone());
    else
        node->properties.remove(kControlStyleNodeProperty);
}

// Display-only node presentation from a patch node: the title on every path, the card layout and control
// style on the trusted path only. One call so the apply sites stay short.
inline void applyNodePresentation(juce::AudioProcessorGraph::Node* node, const juce::DynamicObject* nObj,
                                  bool trusted) {
    applyDisplayNameToNode(node, nObj);
    applyCardLayoutToNode(node, nObj, trusted);
    applyControlStyleToNode(node, nObj, trusted);
}

// Snapshot-restore form of the above (snapshots are always trusted; see restoreCardLayoutOnNode). A snapshot
// without a "displayName" is the whole truth too: undoing a node's first rename must clear the title it gained.
inline void restoreNodePresentation(juce::AudioProcessorGraph::Node* node, const juce::DynamicObject* nObj) {
    if (node != nullptr && nObj != nullptr && !nObj->hasProperty("displayName"))
        node->properties.remove("displayName");
    applyDisplayNameToNode(node, nObj);
    restoreCardLayoutOnNode(node, nObj);
    restoreControlStyleOnNode(node, nObj);
}

// -- Plan-scoped ids and modulation destinations (AIStateMapperModulations.cpp) ----------------

using NodeIdMap = std::map<int, juce::AudioProcessorGraph::NodeID>;

// True when `scope` keeps `nodeId` out of the patch's raw-uid namespace (hidden, or bound to a plan id).
bool scopeHidesNode(const PatchIdScope* scope, juce::AudioProcessorGraph::NodeID nodeId);

// Merge mode: every live node a patch may address by raw uid, then the scope's plan ids on top.
void seedMergeIdMap(const juce::AudioProcessorGraph& graph, const PatchIdScope* scope, NodeIdMap& idMap);

// The node a "remove" entry denotes, or nullopt for one the scope hides.
std::optional<juce::AudioProcessorGraph::NodeID> removalTarget(const NodeIdMap& idMap, const PatchIdScope* scope,
                                                               int patchId);

// The destination channel a modulation entry names: "destParam" resolved on `destProcessor`, else
// "destPort" (0 when absent). nullopt when "destParam" does not resolve.
std::optional<int> modulationDestPort(const juce::DynamicObject& modulation, juce::AudioProcessor* destProcessor);

// The attenuverter carrying source -> dest:destPort (a "removeModulations" entry's target), if any.
std::optional<juce::AudioProcessorGraph::NodeID> findModulationAttenuverter(const juce::AudioProcessorGraph& graph,
                                                                            juce::AudioProcessorGraph::NodeID source,
                                                                            juce::AudioProcessorGraph::NodeID dest,
                                                                            int destPort);

// The "modulations" step of applyJSONToGraph: one attenuverter per entry, skipping an existing routing.
void applyModulationEntries(const juce::Array<juce::var>& modulations, juce::AudioProcessorGraph& graph,
                            NodeIdMap& idMap, bool trusted);

// Writes the attenuverter's curve onto a modulation entry; only a bent curve is written, so an unbent route reads as it
// always did.
void writeModCurve(juce::DynamicObject& entry, const AttenuverterModule& attenuverter);

// -- Saved jack edges on load (AIStateMapperSavedJackEdges.cpp) --------------------------------------

// A saved cable from a joined two-leg output jack (a mono-mode Oscillator or Wavetable with Dual I/O off) that fans
// its left leg onto both legs of a far pair takes the jack's right leg on the far Right instead. Run once the patch's
// connections are in.
void repointFannedTwoLegJackEdges(juce::AudioProcessorGraph& graph);
// A saved cable on an input channel no jack heads moves to the one channel its jack does.
void repointDeadChannelEdges(juce::AudioProcessorGraph& graph);
// Both repairs above, in order: what a load runs once the patch's connections are in.
void repairSavedJackEdges(juce::AudioProcessorGraph& graph);

// Merge-mode auto-connect, MIDI half (AIStateMapperMidiWiring.cpp): each new MIDI-accepting node with no MIDI input
// gets a cable from the Track In (or other MIDI source) of the track whose modules it feeds or modulates.
void autoConnectNewNodesToMidi(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables,
                               const std::set<juce::AudioProcessorGraph::NodeID>& newlyCreatedNodes);

} // namespace detail
} // namespace synth
