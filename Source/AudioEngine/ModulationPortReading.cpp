#include "ModulationPortReading.h"

#include "MacroPortRepair.h"
#include "Modules/MacroControlModule.h"
#include <algorithm>

namespace synth {

namespace {

// The cable that carries `channel` of a port: its only one, or the one on that channel when one module feeds them all.
std::optional<juce::AudioProcessorGraph::Connection>
feedOf(const std::vector<juce::AudioProcessorGraph::Connection>& into, int channel) {
    if (into.size() == 1)
        return into.front();
    std::optional<juce::AudioProcessorGraph::Connection> onChannel;
    for (const auto& cable : into) {
        if (cable.source.nodeID != into.front().source.nodeID)
            return std::nullopt;
        if (cable.destination.channelIndex != channel)
            continue;
        if (onChannel)
            return std::nullopt;
        onChannel = cable;
    }
    return onChannel;
}

} // namespace

juce::AudioProcessorGraph::NodeAndChannel
sourceBehindPorts(const ConnectionIndex& cables, juce::AudioProcessorGraph::NodeAndChannel from,
                  const std::function<bool(juce::AudioProcessorGraph::NodeID)>& isPort,
                  std::vector<juce::AudioProcessorGraph::NodeID>* passedPorts) {
    while (from.nodeID.uid != 0 && isPort(from.nodeID)) {
        const auto feed = feedOf(cables.into(from.nodeID), from.channelIndex);
        if (!feed)
            break;
        if (passedPorts != nullptr)
            passedPorts->push_back(from.nodeID);
        from = feed->source;
    }
    return from;
}

// The attenuverter case is a chain whose attenuverter sits ahead of the port: the chain's own entry ends on the port,
// so this cable is the one that draws the knob's ring.
void readBehindPort(const juce::AudioProcessorGraph& graph, std::optional<ConnectionIndex>& cables,
                    const ModulationRouting& routing, const std::vector<ModulationDisplayInfo>& infos,
                    ModulationDisplayInfo& info) {
    const auto isPort = [&graph](juce::AudioProcessorGraph::NodeID id) {
        const auto* node = graph.getNodeForId(id);
        return node != nullptr && isMacroPortModule(node->getProcessor());
    };
    if (!isPort(routing.sourceNodeID))
        return;
    if (!cables)
        cables.emplace(graph);
    const auto from = sourceBehindPorts(*cables, {routing.sourceNodeID, routing.sourceChannelIndex}, isPort);
    const auto* node = graph.getNodeForId(from.nodeID);
    auto* source = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (source == nullptr || isPort(from.nodeID))
        return;
    info.readingNodeID = from.nodeID;

    // Only an attenuverter has an entry of its own.
    const auto chain = std::find_if(infos.begin(), infos.end(), [&from](const ModulationDisplayInfo& other) {
        return other.attenuverterNodeID == from.nodeID;
    });
    if (chain != infos.end()) {
        info.modSignalValue = chain->modSignalValue;
        info.modSignalPeak = chain->modSignalPeak;
        info.amount = chain->amount;
        info.sourceBipolar = chain->sourceBipolar;
        info.isBypassed = chain->isBypassed;
        return;
    }

    if (const auto* buffer = source->getVisualBuffer()) {
        info.modSignalValue = buffer->latest();
        info.modSignalPeak = buffer->peakAbs();
    }
    auto* macros = dynamic_cast<MacroControlModule*>(source); // each Macros knob has its own polarity
    info.sourceBipolar =
        macros != nullptr ? macros->isModSourceBipolarAt(from.channelIndex) : source->isModSourceBipolar();
}

} // namespace synth
