// HeardVoiceSources.cpp -- which nodes' voices can be heard: a walk back from Audio Output over the audio cables.
#include "HeardVoiceSources.h"

#include "ConnectionIndex.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Modules/ModuleBase.h"
#include "Modules/PolyMidiModule.h"
#include <vector>

namespace synth {

bool carriesAudio(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables,
                  const juce::AudioProcessorGraph::Connection& c) {
    if (c.source.isMIDI())
        return false;
    auto* node = graph.getNodeForId(c.destination.nodeID);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    if (module != nullptr) {
        // A macro port passes its channels straight on, and each onward cable is judged by itself: isSignalEdge would
        // judge a port by its first onward cable only, hiding an audio path that shares the port with a CV cable.
        const auto type = module->getModuleType();
        if (type == ModuleType::MacroInlet || type == ModuleType::MacroOutlet)
            return true;
        const auto role = module->mapInputChannel(c.destination.channelIndex).role;
        if (role == PortRole::Pitch || role == PortRole::Gate)
            return false;
    }
    return isSignalEdge(graph, cables, c);
}

namespace {

using Graph = juce::AudioProcessorGraph;

// A Poly MIDI module's Pitch and Gate fans are control cables, so it is heard when any chain of them (through an
// envelope too) ends in a heard node.
bool drivesHeardNode(const ConnectionIndex& cables, Graph::NodeID from, const std::set<juce::uint32>& heard) {
    std::vector<Graph::NodeID> todo{from};
    std::set<juce::uint32> seen{from.uid};
    while (!todo.empty()) {
        const auto at = todo.back();
        todo.pop_back();
        for (const auto& c : cables.outOf(at)) {
            if (c.source.isMIDI())
                continue;
            if (heard.count(c.destination.nodeID.uid) != 0)
                return true;
            if (seen.insert(c.destination.nodeID.uid).second)
                todo.push_back(c.destination.nodeID);
        }
    }
    return false;
}

} // namespace

std::set<juce::uint32> findHeardVoiceNodes(juce::AudioProcessorGraph& graph) {
    using IO = Graph::AudioGraphIOProcessor;
    const ConnectionIndex cables(graph);
    std::set<juce::uint32> heard;
    std::vector<Graph::NodeID> todo;
    for (auto* node : graph.getNodes()) {
        auto* io = dynamic_cast<IO*>(node->getProcessor());
        if (io != nullptr && io->getType() == IO::audioOutputNode) {
            heard.insert(node->nodeID.uid);
            todo.push_back(node->nodeID);
        }
    }
    while (!todo.empty()) {
        const auto at = todo.back();
        todo.pop_back();
        for (const auto& c : cables.into(at))
            if (carriesAudio(graph, cables, c) && heard.insert(c.source.nodeID.uid).second)
                todo.push_back(c.source.nodeID);
    }
    std::vector<juce::uint32> polySources;
    for (auto* node : graph.getNodes())
        if (dynamic_cast<PolyMidiModule*>(node->getProcessor()) != nullptr &&
            drivesHeardNode(cables, node->nodeID, heard))
            polySources.push_back(node->nodeID.uid);
    heard.insert(polySources.begin(), polySources.end());
    return heard;
}

} // namespace synth
