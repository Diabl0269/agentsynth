// AIStateMapper — patch validation: the untrusted-input security boundary.
//
// validatePatch (and validateNodeParams, its per-node parameter check) reject anything a model
// may not do before applyJSONToGraph ever touches the live graph. The class itself is declared in
// AIStateMapper.h; never relax a check here to raise the AI pass rate — fix validity upstream
// (schema / retry / prompt) instead. See the root CLAUDE.md's trust-boundary invariants.

#include "AIStateMapper.h"

#include "AIStateMapperInternal.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/ModuleSnapshots.h"

#include <array>
#include <cmath>
#include <map>
#include <set>

namespace synth {

namespace {

// -1 is the MIDI sentinel used by graphToJSON/applyJSONToGraph (mapped to
// juce::AudioProcessorGraph::midiChannelIndex on apply); anything else must be a plausible raw
// channel index.
bool isValidPatchPort(int port, bool appData) {
    if (port == -1)
        return true;
    return port >= 0 && port <= (appData ? AIStateMapper::kMaxAppDataPortIndex : AIStateMapper::kMaxPortIndex);
}

// A hosted plugin's Snap inputs start right at kMaxPortIndex, the one number its own channels never used.
bool isPluginSnapPort(const juce::AudioProcessor* processor, int port) {
    return port >= HostedPluginModule::kMaxPluginInputChannels + HostedPluginModule::kMaxModSlots &&
           dynamic_cast<const HostedPluginModule*>(processor) != nullptr;
}

// Renders whatever the model put in an id field, so the rejection names the offending value even
// when it was not a usable integer at all.
juce::String describeId(const juce::var& value) {
    if (value.isVoid())
        return "(missing)";
    const juce::String text = value.toString();
    return text.isEmpty() ? "(empty)" : text;
}

// The ids the patch may legally reference. A rejection that only says "unknown node id" leaves a
// model nothing to aim at on the retry — naming the usable ids is what makes the correction
// actionable, and it is the difference between a retry that converges and one that repeats itself.
juce::String describeKnownIds(const std::set<juce::uint32>& knownIds) {
    if (knownIds.empty())
        return "This patch defines no node ids, so connections and modulations cannot reference any; "
               "every id used must appear as an \"id\" in the \"nodes\" array.";

    juce::StringArray ids;
    for (auto id : knownIds)
        ids.add(juce::String(id));
    return "Valid node ids here are: " + ids.joinIntoString(", ") + ".";
}

// Named step, extracted out of validatePatch to keep that function under the function-size
// ratchet (scripts/check-function-sizes.sh): the untrusted-only reserved top-level keys — each is
// app-authored project data a provider could never legitimately produce, and each is refused
// outright rather than ignored so a later build that starts honouring one of these can't silently
// begin executing provider-authored data. See the per-key comment at each call site's origin
// (docs/ai/patch-format.md#reserved-keys-and-forward-compatibility,
// docs/control/midi-remote.md#persistence-and-the-trust-boundary) for why each one specifically is reserved.
PatchValidationResult checkReservedKeysNotAllowed(const juce::DynamicObject* rootObj) {
    if (rootObj->hasProperty("timeline"))
        return {false, PatchValidationError::TimelineNotAllowed,
                "Patch suggestions must not contain a \"timeline\" property - timeline and automation "
                "data is not accepted from a patch suggestion. Remove it and resend only nodes, "
                "connections and modulations."};

    if (rootObj->hasProperty("macros"))
        return {false, PatchValidationError::MacrosNotAllowed,
                "Patch suggestions must not contain a \"macros\" property - macro grouping is app-authored "
                "canvas data, not accepted from a patch suggestion. Remove it and resend only nodes, "
                "connections and modulations."};

    if (rootObj->hasProperty("midiRemote"))
        return {false, PatchValidationError::MidiRemoteNotAllowed,
                "Patch suggestions must not contain a \"midiRemote\" property - MIDI controller assignments "
                "are app-authored project data, not accepted from a patch suggestion. Remove it and resend "
                "only nodes, connections and modulations."};

    if (rootObj->hasProperty("mixerPanLaw"))
        return {false, PatchValidationError::MixerPanLawNotAllowed,
                "Patch suggestions must not contain a \"mixerPanLaw\" property - the mixer's pan law is an "
                "app-authored per-project setting, not accepted from a patch suggestion. Remove it and resend "
                "only nodes, connections and modulations."};

    if (rootObj->hasProperty("mixerView"))
        return {false, PatchValidationError::MixerViewNotAllowed,
                "Patch suggestions must not contain a \"mixerView\" property - which mixer channels are pinned or "
                "hidden is app-authored project data, not accepted from a patch suggestion. Remove it and resend "
                "only nodes, connections and modulations."};

    if (rootObj->hasProperty("view"))
        return {false, PatchValidationError::ViewNotAllowed,
                "Patch suggestions must not contain a \"view\" property - the canvas zoom and pan are "
                "app-authored project data, not accepted from a patch suggestion. Remove it and resend "
                "only nodes, connections and modulations."};

    if (rootObj->hasProperty("knowledge"))
        return {false, PatchValidationError::KnowledgeNotAllowed,
                "Patch suggestions must not contain a \"knowledge\" property - the song's Knowledge notes are "
                "app-authored project data, not accepted from a patch suggestion. Remove it and resend "
                "only nodes, connections and modulations."};

    return {};
}

// Merge mode: the ids a patch may reference that already exist, and the processor behind each. A
// scope's hidden and bound nodes are left out of the raw-uid namespace, and each bound node is added
// under its plan id instead (see PatchIdScope). Ids the patch also removes are excluded from
// `liveNodesById` — apply processes "remove" first, so re-using such an id creates a genuinely new
// node and aliases nothing.
void collectMergeTargets(const juce::AudioProcessorGraph& graph, const juce::Array<juce::var>* removeList,
                         const PatchIdScope* scope, bool trusted, std::set<juce::uint32>& knownIds,
                         std::map<juce::uint32, juce::AudioProcessor*>& liveNodesById) {
    std::set<juce::uint32> removedIds;
    if (removeList) {
        for (const auto& idVar : *removeList) {
            juce::uint32 removedId = 0;
            if (!detail::extractUnsignedInt(idVar, removedId))
                continue;
            if (scope != nullptr)
                if (auto bound = scope->boundIds.find(removedId); bound != scope->boundIds.end())
                    removedId = bound->second.uid;
            removedIds.insert(removedId);
        }
    }

    const auto unseen = trusted ? std::set<juce::AudioProcessorGraph::NodeID>() : macroSnapshotWiring(graph);
    for (auto* node : graph.getNodes()) {
        if (detail::scopeHidesNode(scope, node->nodeID) || unseen.count(node->nodeID) != 0)
            continue;
        knownIds.insert(node->nodeID.uid);
        if (removedIds.count(node->nodeID.uid) == 0)
            liveNodesById[node->nodeID.uid] = node->getProcessor();
    }
    if (scope == nullptr)
        return;
    for (const auto& [planId, nodeId] : scope->boundIds) {
        knownIds.insert(planId);
        if (auto* node = graph.getNodeForId(nodeId); node != nullptr && removedIds.count(nodeId.uid) == 0)
            liveNodesById[planId] = node->getProcessor();
    }
}

// The processor a modulation's destination id denotes, for resolving "destParam". A node that
// exists (an existing node, including one a merge patch edits in place, or one an earlier plan step
// built) is asked directly; a node only this patch creates is instantiated from its declared type
// with its params applied untrusted, exactly as apply will, once per id.
class ModulationDestLookup {
public:
    ModulationDestLookup(const std::map<juce::uint32, juce::AudioProcessor*>& live, const juce::Array<juce::var>* nodes)
        : live_(live)
        , nodes_(nodes) {}

    juce::AudioProcessor* processorFor(juce::uint32 id) {
        if (auto it = live_.find(id); it != live_.end())
            return it->second;
        if (auto it = probes_.find(id); it != probes_.end())
            return it->second.get();
        if (nodes_ == nullptr)
            return nullptr;
        for (const auto& nVar : *nodes_) {
            auto* nObj = nVar.getDynamicObject();
            juce::uint32 nodeId = 0;
            if (nObj == nullptr || !detail::extractUnsignedInt(nObj->getProperty("id"), nodeId) || nodeId != id)
                continue;
            auto probe = AIStateMapper::createModule(nObj->getProperty("type").toString());
            if (probe == nullptr)
                return nullptr;
            if (auto* params = nObj->getProperty("params").getDynamicObject())
                AIStateMapper::applyUntrustedParams(probe.get(), params);
            auto* raw = probe.get();
            probes_[id] = std::move(probe);
            return raw;
        }
        return nullptr;
    }

private:
    const std::map<juce::uint32, juce::AudioProcessor*>& live_;
    const juce::Array<juce::var>* nodes_;
    std::map<juce::uint32, std::unique_ptr<juce::AudioProcessor>> probes_;
};

// The parameter ids `module` can be modulated on, for a rejection the model can act on.
juce::String describeModulatableParams(ModuleBase& module) {
    juce::StringArray ids;
    for (const auto& target : module.getModulationTargets())
        if (const auto* param = module.parameterForModTarget(target);
            param != nullptr && detail::modelVisibleParam(module, const_cast<juce::RangedAudioParameter*>(param)))
            ids.addIfNotAlreadyThere(param->paramID);
    return ids.isEmpty() ? juce::String("none") : ids.joinIntoString(", ");
}

// A modulation names its destination channel by "destPort", by "destParam" (a parameter id,
// resolved through ModuleBase::modulationChannelForParam - the canvas modulator picker's own rule),
// or by both when they agree. Neither is a rejection: a missing "destPort" used to be read as port 0,
// which on most modules is the AUDIO input, so a model that forgot it silently modulated the wrong
// thing.
PatchValidationResult checkModulationDestination(const juce::DynamicObject& mObj, juce::uint32 dest,
                                                 ModulationDestLookup& lookup, bool appData) {
    const bool hasPort = mObj.hasProperty("destPort");
    const bool hasParam = mObj.hasProperty("destParam");
    if (!hasPort && !hasParam)
        return {false, PatchValidationError::ModulationInvalidPort,
                "Modulation onto node " + juce::String(dest) +
                    " names no destination. One of \"destParam\" (the parameter id to modulate, e.g. \"cutoff\") "
                    "or \"destPort\" is required."};

    int destPort = -1;
    if (hasPort) {
        // Modulation ports are always real audio/CV channels, never MIDI — reject the -1
        // sentinel here even though it's legal for plain connections.
        destPort = static_cast<int>(mObj.getProperty("destPort"));
        if (destPort < 0 || !isValidPatchPort(destPort, appData) ||
            (!appData && isPluginSnapPort(lookup.processorFor(dest), destPort)))
            return {false, PatchValidationError::ModulationInvalidPort, "Modulation destPort out of range."};
    }
    if (!hasParam)
        return {};

    const juce::var paramVar = mObj.getProperty("destParam");
    if (!paramVar.isString() || paramVar.toString().isEmpty())
        return {false, PatchValidationError::ModulationInvalidPort,
                "Modulation \"destParam\" must be a non-empty parameter id string."};
    const juce::String paramId = paramVar.toString();
    auto* module = dynamic_cast<ModuleBase*>(lookup.processorFor(dest));
    int resolved = module != nullptr ? module->modulationChannelForParam(paramId) : -1;
    if (resolved >= 0 && dynamic_cast<DrumKitModule*>(module) != nullptr && resolved >= DrumKitModule::kPadModSlotBase)
        resolved = -1; // a jack the model may not name (a Drum Kit's pad cable)
    if (resolved < 0)
        return {false, PatchValidationError::ModulationInvalidPort,
                "Modulation destParam \"" + paramId + "\" is not a parameter node " + juce::String(dest) +
                    " can be modulated on. Its modulatable parameters are: " +
                    (module != nullptr ? describeModulatableParams(*module) : juce::String("none")) + "."};
    if (hasPort && destPort != resolved)
        return {false, PatchValidationError::ModulationInvalidPort,
                "Modulation onto node " + juce::String(dest) + " gives destPort " + juce::String(destPort) +
                    " and destParam \"" + paramId + "\", which is port " + juce::String(resolved) +
                    ". They disagree; give only \"destParam\"."};
    return {};
}

// Internal-only types are refused here, on the validator itself, rather than being left to the schema's `type` enum.
// The schema is a hint the backend enforces as a grammar for OUR provider; a patch can also arrive from a local model,
// or from any future caller that never saw the schema, and "non-authorable" has to mean untrusted-unreachable, not
// merely un-suggested. The trusted path is untouched (our own saves must round-trip a Track In node), and a caller
// gating app-authored data it is about to apply trusted opts out via allowInternalModuleTypes (see AIStateMapper.h).
// Snapshots are the user's own stored settings: app data only, like the reserved top-level keys.
PatchValidationResult checkNotAppDataOnly(const juce::DynamicObject& node, const juce::String& type) {
    if (detail::isInternalOnlyModule(type))
        return {false, PatchValidationError::InternalModuleNotAllowed,
                "Module type \"" + type +
                    "\" is internal to the app and cannot be created from a patch. Use one of the module "
                    "types listed in the schema."};
    if (node.hasProperty(kSnapshotsNodeKey))
        return {false, PatchValidationError::SnapshotsNotAllowed,
                "A node cannot carry \"" + juce::String(kSnapshotsNodeKey) + "\". Set \"params\" instead."};
    return {};
}

PatchValidationResult checkConnectionEntries(const juce::Array<juce::var>& connList,
                                             const std::set<juce::uint32>& knownIds, ModulationDestLookup& lookup,
                                             bool appData) {
    for (const auto& cVar : connList) {
        auto* cObj = cVar.getDynamicObject();
        if (!cObj)
            return {false, PatchValidationError::ConnectionEntryInvalid, "Connection entry is not an object."};

        juce::uint32 src = 0, dst = 0;
        if (!detail::extractUnsignedInt(cObj->getProperty("src"), src) || knownIds.count(src) == 0)
            return {false, PatchValidationError::ConnectionUnknownNode,
                    "Connection references unknown source node id " + describeId(cObj->getProperty("src")) + ". " +
                        describeKnownIds(knownIds)};
        if (!detail::extractUnsignedInt(cObj->getProperty("dst"), dst) || knownIds.count(dst) == 0)
            return {false, PatchValidationError::ConnectionUnknownNode,
                    "Connection references unknown destination node id " + describeId(cObj->getProperty("dst")) + ". " +
                        describeKnownIds(knownIds)};
        if (src == dst)
            return {false, PatchValidationError::ConnectionSelfCycle,
                    "Connection would create a self-cycle (src == dst == " + juce::String(src) + ")."};

        int srcPort = static_cast<int>(cObj->getProperty("srcPort"));
        int dstPort = static_cast<int>(cObj->getProperty("dstPort"));
        if (!isValidPatchPort(srcPort, appData) || !isValidPatchPort(dstPort, appData) ||
            (!appData && isPluginSnapPort(lookup.processorFor(dst), dstPort)))
            return {false, PatchValidationError::ConnectionInvalidPort, "Connection port index out of range."};
    }
    return {};
}

PatchValidationResult checkModulationEntries(const juce::Array<juce::var>& modList,
                                             const std::set<juce::uint32>& knownIds, ModulationDestLookup& lookup,
                                             bool appData) {
    for (const auto& mVar : modList) {
        auto* mObj = mVar.getDynamicObject();
        if (!mObj)
            return {false, PatchValidationError::ModulationEntryInvalid, "Modulation entry is not an object."};

        juce::uint32 source = 0, dest = 0;
        if (!detail::extractUnsignedInt(mObj->getProperty("source"), source) || knownIds.count(source) == 0)
            return {false, PatchValidationError::ModulationUnknownNode,
                    "Modulation references unknown source node id " + describeId(mObj->getProperty("source")) + ". " +
                        describeKnownIds(knownIds)};
        if (!detail::extractUnsignedInt(mObj->getProperty("dest"), dest) || knownIds.count(dest) == 0)
            return {false, PatchValidationError::ModulationUnknownNode,
                    "Modulation references unknown destination node id " + describeId(mObj->getProperty("dest")) +
                        ". " + describeKnownIds(knownIds)};
        // A user may modulate a module from its own output, so the app's own saved data is allowed to hold it.
        if (source == dest && !appData)
            return {false, PatchValidationError::ModulationSelfCycle,
                    "Modulation would create a self-cycle (source == dest == " + juce::String(source) + ")."};

        if (const auto destination = checkModulationDestination(*mObj, dest, lookup, appData); !destination.ok)
            return destination;

        if (mObj->hasProperty("sourcePort")) {
            int sourcePort = static_cast<int>(mObj->getProperty("sourcePort"));
            if (sourcePort < 0 || !isValidPatchPort(sourcePort, appData))
                return {false, PatchValidationError::ModulationInvalidPort, "Modulation sourcePort out of range."};
        }
    }
    return {};
}

// The top-level lists' size bounds, in validatePatch's order: nodes, connections, modulations, remove,
// removeModulations. A model's patch gets the model bounds; the app's own data (allowInternalModuleTypes: a project,
// a plugin session, a snippet) the much larger app-data bounds, which only stop a tampered file.
PatchValidationResult checkListSizes(const std::array<const juce::Array<juce::var>*, 5>& lists, bool appData) {
    struct Bound {
        int model, app;
        PatchValidationError error;
        const char* noun;
    };
    static constexpr std::array<Bound, 5> bounds{{
        {AIStateMapper::kMaxNodes, AIStateMapper::kMaxAppDataNodes, PatchValidationError::TooManyNodes, "nodes"},
        {AIStateMapper::kMaxConnections, AIStateMapper::kMaxAppDataConnections,
         PatchValidationError::TooManyConnections, "connections"},
        {AIStateMapper::kMaxModulations, AIStateMapper::kMaxAppDataModulations,
         PatchValidationError::TooManyModulations, "modulations"},
        {AIStateMapper::kMaxRemovals, AIStateMapper::kMaxAppDataRemovals, PatchValidationError::TooManyRemovals,
         "removals"},
        {AIStateMapper::kMaxRemoveModulations, AIStateMapper::kMaxAppDataRemovals,
         PatchValidationError::TooManyRemoveModulations, "modulation removals"},
    }};
    for (size_t i = 0; i < bounds.size(); ++i) {
        const int limit = appData ? bounds[i].app : bounds[i].model;
        if (lists[i] != nullptr && lists[i]->size() > limit)
            return {false, bounds[i].error,
                    "Patch has " + juce::String(lists[i]->size()) + " " + bounds[i].noun + ", exceeding the limit of " +
                        juce::String(limit) + "."};
    }
    return {};
}

} // namespace

juce::String patchValidationErrorName(PatchValidationError error) {
    switch (error) {
    case PatchValidationError::None:
        return "None";
    case PatchValidationError::NotAnObject:
        return "NotAnObject";
    case PatchValidationError::MissingNodesOrRemove:
        return "MissingNodesOrRemove";
    case PatchValidationError::NodesNotArray:
        return "NodesNotArray";
    case PatchValidationError::ConnectionsNotArray:
        return "ConnectionsNotArray";
    case PatchValidationError::ModulationsNotArray:
        return "ModulationsNotArray";
    case PatchValidationError::RemoveNotArray:
        return "RemoveNotArray";
    case PatchValidationError::RemoveModulationsNotArray:
        return "RemoveModulationsNotArray";
    case PatchValidationError::TooManyNodes:
        return "TooManyNodes";
    case PatchValidationError::TooManyConnections:
        return "TooManyConnections";
    case PatchValidationError::TooManyModulations:
        return "TooManyModulations";
    case PatchValidationError::TooManyRemovals:
        return "TooManyRemovals";
    case PatchValidationError::TooManyRemoveModulations:
        return "TooManyRemoveModulations";
    case PatchValidationError::NodeEntryInvalid:
        return "NodeEntryInvalid";
    case PatchValidationError::NodeIdInvalid:
        return "NodeIdInvalid";
    case PatchValidationError::NodeTypeInvalid:
        return "NodeTypeInvalid";
    case PatchValidationError::UnknownNodeType:
        return "UnknownNodeType";
    case PatchValidationError::DuplicateNodeId:
        return "DuplicateNodeId";
    case PatchValidationError::NodeIdTypeMismatch:
        return "NodeIdTypeMismatch";
    case PatchValidationError::InvalidParameterValue:
        return "InvalidParameterValue";
    case PatchValidationError::InvalidChoiceValue:
        return "InvalidChoiceValue";
    case PatchValidationError::UnknownParameterKey:
        return "UnknownParameterKey";
    case PatchValidationError::ConnectionEntryInvalid:
        return "ConnectionEntryInvalid";
    case PatchValidationError::ConnectionUnknownNode:
        return "ConnectionUnknownNode";
    case PatchValidationError::ConnectionInvalidPort:
        return "ConnectionInvalidPort";
    case PatchValidationError::ConnectionSelfCycle:
        return "ConnectionSelfCycle";
    case PatchValidationError::ModulationEntryInvalid:
        return "ModulationEntryInvalid";
    case PatchValidationError::ModulationUnknownNode:
        return "ModulationUnknownNode";
    case PatchValidationError::ModulationInvalidPort:
        return "ModulationInvalidPort";
    case PatchValidationError::ModulationSelfCycle:
        return "ModulationSelfCycle";
    case PatchValidationError::RemoveEntryInvalid:
        return "RemoveEntryInvalid";
    case PatchValidationError::RemoveModulationEntryInvalid:
        return "RemoveModulationEntryInvalid";
    case PatchValidationError::TimelineNotAllowed:
        return "TimelineNotAllowed";
    case PatchValidationError::MacrosNotAllowed:
        return "MacrosNotAllowed";
    case PatchValidationError::MidiRemoteNotAllowed:
        return "MidiRemoteNotAllowed";
    case PatchValidationError::InternalModuleNotAllowed:
        return "InternalModuleNotAllowed";
    case PatchValidationError::MixerPanLawNotAllowed:
        return "MixerPanLawNotAllowed";
    case PatchValidationError::MixerViewNotAllowed:
        return "MixerViewNotAllowed";
    case PatchValidationError::ViewNotAllowed:
        return "ViewNotAllowed";
    case PatchValidationError::KnowledgeNotAllowed:
        return "KnowledgeNotAllowed";
    case PatchValidationError::SnapshotsNotAllowed:
        return "SnapshotsNotAllowed";
    }
    return "Unknown";
}

PatchValidationResult AIStateMapper::validateNodeParams(juce::AudioProcessor* processor,
                                                        const juce::DynamicObject* paramsObj) {
    std::set<juce::String> knownParamIds;
    for (auto* param : processor->getParameters()) {
        if (auto* p = dynamic_cast<juce::RangedAudioParameter*>(param))
            knownParamIds.insert(p->paramID);
    }

    // applyParamsToProcessor (see file) only ever walks the processor's real parameters and looks
    // each one up BY NAME in this object — a key that doesn't match any real paramID is never
    // visited there, so it is silently dropped and the parameter is left at its default instead of
    // being rejected. Catch that here so the mismatch surfaces as a validation failure and the
    // retry/repair loop actually engages, rather than reporting success on a patch that quietly did
    // less than it claimed.
    for (const auto& entry : paramsObj->getProperties()) {
        const juce::String key = entry.name.toString();
        if (knownParamIds.count(key) == 0) {
            // A parameter the module dropped but still adopts (adoptLegacyParams): old saves and patches use it.
            if (const auto* module = dynamic_cast<const ModuleBase*>(processor); module && module->isLegacyParamId(key))
                continue;
            // Name the real parameter IDs, not just that one was wrong — same reasoning as
            // describeKnownIds() above: a retry that can't see the valid options re-rolls blind.
            juce::StringArray ids;
            for (const auto& id : knownParamIds)
                if (!detail::isUnexposedParam(*processor, id) && // known, so it loads, but never named to the model
                    !isSnapParamId(id) &&
                    !(dynamic_cast<const DrumKitModule*>(processor) && DrumKitModule::isHiddenFromModel(id)))
                    ids.add(id);
            return {false, PatchValidationError::UnknownParameterKey,
                    "Unknown parameter \"" + key +
                        "\" - it doesn't match any real parameter on this module and would be silently ignored, "
                        "leaving that value at its default. This module's actual parameter IDs are: " +
                        ids.joinIntoString(", ") + "."};
        }
    }

    for (auto* param : processor->getParameters()) {
        auto* p = dynamic_cast<juce::RangedAudioParameter*>(param);
        if (!p || !paramsObj->hasProperty(p->paramID))
            continue;

        juce::var jsonValue = paramsObj->getProperty(p->paramID);
        bool isNumeric = jsonValue.isDouble() || jsonValue.isInt() || jsonValue.isInt64();

        if (auto* choice = dynamic_cast<juce::AudioParameterChoice*>(p)) {
            if (jsonValue.isString()) {
                if (findChoiceIndex(choice, jsonValue.toString()) < 0) {
                    return {false, PatchValidationError::InvalidChoiceValue,
                            "Unrecognized choice \"" + jsonValue.toString() + "\" for parameter \"" + p->paramID +
                                "\"."};
                }
            } else if (isNumeric) {
                if (!std::isfinite(static_cast<double>(jsonValue))) {
                    return {false, PatchValidationError::InvalidParameterValue,
                            "Non-finite value for parameter \"" + p->paramID + "\"."};
                }
                // An index the list does not have would be clamped to its first or last entry: say so instead.
                const double index = static_cast<double>(jsonValue);
                if (index < -0.5 || index > choice->choices.size() - 0.5) {
                    return {false, PatchValidationError::InvalidChoiceValue,
                            "Choice index " + juce::String(index) + " is out of range for parameter \"" + p->paramID +
                                "\" (0 to " + juce::String(choice->choices.size() - 1) + ")."};
                }
            } else {
                return {false, PatchValidationError::InvalidParameterValue,
                        "Invalid value for choice parameter \"" + p->paramID + "\"."};
            }
        } else if (dynamic_cast<juce::AudioParameterBool*>(p) != nullptr) {
            // Any JSON value is coercible to bool; nothing to reject.
        } else {
            if (!isNumeric && !jsonValue.isBool()) {
                return {false, PatchValidationError::InvalidParameterValue,
                        "Invalid value for parameter \"" + p->paramID + "\"."};
            }
            if (isNumeric && !std::isfinite(static_cast<double>(jsonValue))) {
                return {false, PatchValidationError::InvalidParameterValue,
                        "Non-finite value for parameter \"" + p->paramID + "\"."};
            }
        }
    }
    return {};
}

PatchValidationResult AIStateMapper::validatePatch(const juce::var& json, const juce::AudioProcessorGraph& graph,
                                                   bool clearExisting, bool trusted, bool allowInternalModuleTypes,
                                                   const PatchIdScope* scope) {
    if (!json.isObject())
        return {false, PatchValidationError::NotAnObject, "Root is not an object."};
    auto* rootObj = json.getDynamicObject();
    if (!rootObj)
        return {false, PatchValidationError::NotAnObject, "Root dynamic object is null."};

    const juce::Array<juce::var>* nodesList = nullptr;
    if (rootObj->hasProperty("nodes")) {
        nodesList = rootObj->getProperty("nodes").getArray();
        if (nodesList == nullptr)
            return {false, PatchValidationError::NodesNotArray, "'nodes' property is not an array."};
    } else if (!rootObj->hasProperty("remove")) {
        return {false, PatchValidationError::MissingNodesOrRemove, "'nodes' and 'remove' properties are both missing."};
    }

    const juce::Array<juce::var>* connList = nullptr;
    if (rootObj->hasProperty("connections")) {
        connList = rootObj->getProperty("connections").getArray();
        if (connList == nullptr)
            return {false, PatchValidationError::ConnectionsNotArray, "'connections' property is not an array."};
    }

    const juce::Array<juce::var>* modList = nullptr;
    if (rootObj->hasProperty("modulations")) {
        modList = rootObj->getProperty("modulations").getArray();
        if (modList == nullptr)
            return {false, PatchValidationError::ModulationsNotArray, "'modulations' property is not an array."};
    }

    const juce::Array<juce::var>* removeList = nullptr;
    if (rootObj->hasProperty("remove")) {
        removeList = rootObj->getProperty("remove").getArray();
        if (removeList == nullptr)
            return {false, PatchValidationError::RemoveNotArray, "'remove' property is not an array."};
    }

    const juce::Array<juce::var>* removeModList = nullptr;
    if (rootObj->hasProperty("removeModulations")) {
        removeModList = rootObj->getProperty("removeModulations").getArray();
        if (removeModList == nullptr)
            return {false, PatchValidationError::RemoveModulationsNotArray,
                    "'removeModulations' property is not an array."};
    }

    // Trusted callers (locally-authored JSON: the user's own saved presets, undo/redo replay)
    // keep the legacy, purely-structural validation above and skip the strict checks below.
    if (trusted)
        return {};

    // "timeline"/"macros"/"midiRemote" are reserved for app-authored project data and are refused
    // here rather than ignored — see checkReservedKeysNotAllowed's own comment. Same class of rule
    // as the node "state" blob (see applyExtraStateToProcessor).
    if (const auto reserved = checkReservedKeysNotAllowed(rootObj); !reserved.ok)
        return reserved;

    if (const auto sizes =
            checkListSizes({nodesList, connList, modList, removeList, removeModList}, allowInternalModuleTypes);
        !sizes.ok)
        return sizes;

    // Ids this patch may legally reference: nodes it creates, plus (in merge mode) nodes that
    // already exist in the live graph and any plan ids the scope binds. Populated fully before any
    // connection/modulation is checked, and nothing here mutates the graph. `liveNodesById` is the
    // node each patch id would land on, so a patch node that reuses an existing id for a DIFFERENT
    // module can be rejected before anything is touched (see below).
    if (clearExisting)
        scope = nullptr;
    std::set<juce::uint32> knownIds;
    std::map<juce::uint32, juce::AudioProcessor*> liveNodesById;
    if (!clearExisting)
        collectMergeTargets(graph, removeList, scope, allowInternalModuleTypes, knownIds, liveNodesById);

    std::set<juce::uint32> patchNodeIds;
    if (nodesList) {
        for (const auto& nVar : *nodesList) {
            auto* nObj = nVar.getDynamicObject();
            if (!nObj)
                return {false, PatchValidationError::NodeEntryInvalid, "Node entry is not an object."};

            if (!nObj->hasProperty("id"))
                return {false, PatchValidationError::NodeIdInvalid, "Node is missing 'id'."};
            juce::uint32 nodeId = 0;
            if (!detail::extractUnsignedInt(nObj->getProperty("id"), nodeId))
                return {false, PatchValidationError::NodeIdInvalid,
                        "Node 'id' must be an integer within uint32 range."};

            if (!nObj->hasProperty("type"))
                return {false, PatchValidationError::NodeTypeInvalid, "Node is missing 'type'."};
            juce::var typeVar = nObj->getProperty("type");
            if (!typeVar.isString())
                return {false, PatchValidationError::NodeTypeInvalid, "Node 'type' must be a string."};
            juce::String type = typeVar.toString();
            if (type.isEmpty() || type.length() > kMaxTypeNameLength)
                return {false, PatchValidationError::NodeTypeInvalid,
                        "Node 'type' must be 1-" + juce::String(kMaxTypeNameLength) + " characters."};

            if (patchNodeIds.count(nodeId) > 0)
                return {false, PatchValidationError::DuplicateNodeId,
                        "Duplicate node id " + juce::String(nodeId) + " within patch."};
            if (scope != nullptr && scope->boundIds.count(nodeId) > 0)
                return {false, PatchValidationError::DuplicateNodeId,
                        "Node id " + juce::String(nodeId) +
                            " is already an instrumentId, envelope id or insert id of an addInstrumentTrack op. "
                            "Every id in the response must be distinct."};
            patchNodeIds.insert(nodeId);

            if (!allowInternalModuleTypes)
                if (auto refusal = checkNotAppDataOnly(*nObj, type); !refusal.ok)
                    return refusal;

            // Resolve the type via the real factory up front, rather than discovering an
            // unknown type mid-apply after other nodes may already have been created.
            auto probe = createModule(type);
            if (!probe)
                return {false, PatchValidationError::UnknownNodeType, "Unknown module type: \"" + type + "\"."};

            // Merge mode: an id that already names a live node of a DIFFERENT type is an identity
            // collision, not a new module. Applying it would create a second node and rebind
            // idMap[id] to it, so every later connection/modulation in the same patch that meant
            // the ORIGINAL node silently re-points at the new one. Reject the patch whole — the
            // model has to pick an unused id (or match the existing type to edit it in place).
            // Checked after the factory probe so a made-up type is still reported as such.
            if (auto live = liveNodesById.find(nodeId); live != liveNodesById.end()) {
                if (!detail::patchTypeMatchesProcessor(live->second, type))
                    return {false, PatchValidationError::NodeIdTypeMismatch,
                            "Node id " + juce::String(nodeId) + " already exists in this patch as a \"" +
                                getFactoryTypeName(live->second) + "\", so it cannot be declared as a \"" + type +
                                "\". Give a new module an id that no existing node uses, or repeat the existing "
                                "type to change that module's parameters instead."};
            }

            if (nObj->hasProperty("params")) {
                if (auto* pObj = nObj->getProperty("params").getDynamicObject()) {
                    auto paramResult = validateNodeParams(probe.get(), pObj);
                    if (!paramResult.ok)
                        return paramResult;
                }
            }
        }
    }
    knownIds.insert(patchNodeIds.begin(), patchNodeIds.end());

    ModulationDestLookup lookup(liveNodesById, nodesList);
    if (connList)
        if (const auto cables = checkConnectionEntries(*connList, knownIds, lookup, allowInternalModuleTypes);
            !cables.ok)
            return cables;

    if (modList)
        if (const auto mods = checkModulationEntries(*modList, knownIds, lookup, allowInternalModuleTypes); !mods.ok)
            return mods;

    if (removeList) {
        for (const auto& idVar : *removeList) {
            juce::uint32 tmp = 0;
            if (!detail::extractUnsignedInt(idVar, tmp))
                return {false, PatchValidationError::RemoveEntryInvalid,
                        "Entries in 'remove' must be integers within uint32 range."};
        }
    }

    if (removeModList) {
        for (const auto& rVar : *removeModList) {
            auto* rObj = rVar.getDynamicObject();
            juce::uint32 tmp = 0;
            if (!rObj || !rObj->hasProperty("source") ||
                !detail::extractUnsignedInt(rObj->getProperty("source"), tmp) || !rObj->hasProperty("dest") ||
                !detail::extractUnsignedInt(rObj->getProperty("dest"), tmp) || !rObj->hasProperty("destPort"))
                return {false, PatchValidationError::RemoveModulationEntryInvalid,
                        "Invalid 'removeModulations' entry."};
        }
    }

    return {};
}

} // namespace synth
