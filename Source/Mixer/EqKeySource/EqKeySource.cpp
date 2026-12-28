#include "EqKeySource.h"

#include "AudioEngine/ConnectionIndex.h"
#include "MacroSet.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerGraphLookup.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Modules/FX/ParametricEQModule.h"
#include <algorithm>
#include <set>

namespace synth {

namespace {
using NodeID = juce::AudioProcessorGraph::NodeID;
using Connection = juce::AudioProcessorGraph::Connection;

ParametricEQModule* eqAt(juce::AudioProcessorGraph& graph, NodeID id) {
    return dynamic_cast<ParametricEQModule*>(processorFor(graph, id));
}

NodeID nodeWithUuid(juce::AudioProcessorGraph& graph, const juce::String& uuid) {
    for (auto* node : graph.getNodes())
        if (uuid.isNotEmpty() && node->properties["uuid"].toString() == uuid)
            return node->nodeID;
    return {};
}

bool isBandListeningTo(const ParametricEQModule& eq, int key, int exceptBand) {
    for (int b = 0; b < ParametricEQModule::kMaxBands; ++b)
        if (b != exceptBand && eq.isBandShown(b) && eq.getBandKey(b) == key)
            return true;
    return false;
}

/** The cables of one send slot, macro ports followed: those only the way to key `key` of `eq` uses, and how many ends
 * the slot reaches besides it. */
struct SlotCables {
    std::vector<Connection> onKey;
    int elsewhere = 0;
};

/** Follows `conn` to every end it reaches (a port's cable may fan out, as to both EQs once a track was duplicated) and
 *  returns whether all of them are the key; if so, `conn` joins `found.onKey`. */
bool followToKey(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables, const Connection& conn, NodeID eq,
                 int key, SlotCables& found, int depth = 0) {
    std::vector<Connection> onward;
    if (depth < 16 && isMacroPortNode(processorFor(graph, conn.destination.nodeID)))
        for (const auto& next : cables.outOf(conn.destination.nodeID))
            if (next.source.channelIndex == conn.destination.channelIndex)
                onward.push_back(next);
    bool onlyKey = true;
    if (onward.empty()) {
        const auto* module = eqAt(graph, eq);
        onlyKey = conn.destination.nodeID == eq && module != nullptr &&
                  module->sidechainKeyIndexOf(conn.destination.channelIndex) == key;
        found.elsewhere += onlyKey ? 0 : 1;
    }
    for (const auto& next : onward)
        onlyKey = followToKey(graph, cables, next, eq, key, found, depth + 1) && onlyKey;
    if (onlyKey)
        found.onKey.push_back(conn);
    return onlyKey;
}

SlotCables slotCablesOf(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables, NodeID strip, int slot,
                        NodeID eq, int key) {
    SlotCables found;
    for (const auto& conn : cables.outOf(strip))
        if (conn.source.channelIndex == ChannelStripModule::sendLeftChannel(slot) ||
            conn.source.channelIndex == ChannelStripModule::sendRightChannel(slot))
            followToKey(graph, cables, conn, eq, key, found);
    return found;
}

// A key whose channel has two sends into it cannot say which of them the pick made, so neither is touched. A send that
// feeds something else too (the copy a track duplicate made) only loses its cables to this key.
bool unplugPickedKey(juce::AudioProcessorGraph& graph, NodeID eq, int key, NodeID strip) {
    auto* source = stripAt(graph, strip);
    if (source == nullptr)
        return false;
    const ConnectionIndex cables(graph);
    int pickedSlot = -1;
    SlotCables picked;
    for (int slot = 0; slot < ChannelStripModule::kMaxSends; ++slot) {
        if (!source->isSendActive(slot))
            continue;
        auto found = slotCablesOf(graph, cables, strip, slot, eq, key);
        if (found.onKey.empty())
            continue;
        if (pickedSlot >= 0)
            return false;
        pickedSlot = slot;
        picked = std::move(found);
    }
    if (pickedSlot < 0)
        return false;
    if (picked.elsewhere == 0)
        return removeSend(graph, strip, pickedSlot);
    for (const auto& conn : picked.onKey)
        graph.removeConnection(conn);
    return true;
}

int keyFedOnlyBy(juce::AudioProcessorGraph& graph, NodeID eq, NodeID strip) {
    for (int key = 0; key < ParametricEQModule::kNumKeys; ++key)
        if (findEqKeyFeeders(graph, eq, key) == std::vector<NodeID>{strip})
            return key;
    return -1;
}

// A key with no cable that another band still names is not free: that band lost its source, and a new cable there would
// quietly make it listen to a channel nobody chose for it.
int freeKeyFor(juce::AudioProcessorGraph& graph, NodeID eq, int band) {
    for (int key = 0; key < ParametricEQModule::kNumKeys; ++key)
        if (findEqKeyFeeders(graph, eq, key).empty() && !isBandListeningTo(*eqAt(graph, eq), key, band))
            return key;
    return -1;
}

bool hasFreeSend(const ChannelStripModule& strip) {
    for (int slot = 0; slot < ChannelStripModule::kMaxSends; ++slot)
        if (!strip.isSendActive(slot))
            return true;
    return false;
}
} // namespace

std::vector<NodeID> findEqKeyFeeders(juce::AudioProcessorGraph& graph, NodeID eq, int key) {
    const auto* module = eqAt(graph, eq);
    if (module == nullptr || key < 0)
        return {};
    const ConnectionIndex cables(graph);
    std::set<juce::uint32> feeders, visited;
    std::vector<Connection> pending;
    for (const auto& conn : cables.into(eq))
        if (!conn.destination.isMIDI() && module->sidechainKeyIndexOf(conn.destination.channelIndex) == key)
            pending.push_back(conn);
    while (!pending.empty()) {
        const auto source = pending.back().source.nodeID;
        pending.pop_back();
        if (!isMacroPortNode(processorFor(graph, source)))
            feeders.insert(source.uid);
        else if (visited.insert(source.uid).second)
            for (const auto& conn : cables.into(source))
                pending.push_back(conn);
    }
    std::vector<NodeID> out;
    for (const auto uid : feeders)
        out.push_back(NodeID{uid});
    return out;
}

std::vector<EqKeySource> listEqKeySources(juce::AudioProcessorGraph& graph, NodeID eq) {
    std::vector<EqKeySource> sources;
    if (eqAt(graph, eq) == nullptr)
        return sources;
    for (auto* node : graph.getNodes())
        if (isSendTargetLegal(graph, node->nodeID, SendTarget{eq, true, 0}))
            sources.push_back({node->nodeID, keyFedOnlyBy(graph, eq, node->nodeID)});
    std::sort(sources.begin(), sources.end(),
              [](const EqKeySource& a, const EqKeySource& b) { return a.strip.uid < b.strip.uid; });
    return sources;
}

bool releaseUnusedEqKeys(juce::AudioProcessorGraph& graph, NodeID eq) {
    auto* module = eqAt(graph, eq);
    if (module == nullptr)
        return false;
    bool unplugged = false;
    for (int key = 0; key < ParametricEQModule::kNumKeys; ++key) {
        const auto pick = module->getPickedKey(key);
        if (pick.sourceUuid.isEmpty() || isBandListeningTo(*module, key, -1))
            continue;
        unplugged = unplugPickedKey(graph, eq, key, nodeWithUuid(graph, pick.sourceUuid)) || unplugged;
        module->setPickedKey(key, {});
    }
    return unplugged;
}

void pickEqBandKey(juce::AudioProcessorGraph& graph, NodeID eq, int band, int key) {
    if (auto* module = eqAt(graph, eq)) {
        module->setBandKey(band, key);
        releaseUnusedEqKeys(graph, eq);
    }
}

// The band leaves its old key before the new one is chosen, so trying source after source on one band keeps one key in
// use. Every refusal is therefore settled first, while nothing has changed: the old key's own send and key count as
// free when this band is the last to use them.
EqKeyPick pickEqBandSource(juce::AudioProcessorGraph& graph, const MacroSet* macros, NodeID eq, int band,
                           NodeID strip) {
    auto* module = eqAt(graph, eq);
    if (module == nullptr || band < 0 || band >= ParametricEQModule::kMaxBands ||
        !isSendTargetLegal(graph, strip, SendTarget{eq, true, 0}))
        return EqKeyPick::notAllowed;

    if (const int shared = keyFedOnlyBy(graph, eq, strip); shared >= 0) {
        pickEqBandKey(graph, eq, band, shared);
        return EqKeyPick::picked;
    }

    const int oldKey = module->getBandKey(band);
    const bool freesOldKey = oldKey >= 0 && module->getPickedKey(oldKey).sourceUuid.isNotEmpty() &&
                             !isBandListeningTo(*module, oldKey, band);
    if (!hasFreeSend(*stripAt(graph, strip)))
        return EqKeyPick::noFreeSend;
    const auto oldPick = freesOldKey ? module->getPickedKey(oldKey) : ParametricEQModule::PickedKey{};
    const auto oldFeeders = findEqKeyFeeders(graph, eq, oldKey);
    const bool oldKeyEmpties =
        freesOldKey && oldFeeders == std::vector<NodeID>{nodeWithUuid(graph, oldPick.sourceUuid)};
    if (freeKeyFor(graph, eq, band) < 0 && !oldKeyEmpties)
        return EqKeyPick::allKeysInUse;

    pickEqBandKey(graph, eq, band, -1);
    const int key = freeKeyFor(graph, eq, band);
    if (key < 0 || addSend(graph, strip, SendTarget{eq, true, key}) < 0) {
        module->setBandKey(band, oldKey);
        return EqKeyPick::allKeysInUse;
    }
    auto* node = graph.getNodeForId(strip);
    if (node->properties["uuid"].toString().isEmpty()) {
        const auto uuid = juce::Uuid().toString();
        node->properties.set("uuid", uuid);
        stripAt(graph, strip)->setNodeUuid(uuid);
    }
    module->setPickedKey(key, {node->properties["uuid"].toString(), sendTargetName(graph, macros, strip)});
    module->setBandKey(band, key);
    return EqKeyPick::picked;
}

} // namespace synth
