// Concern: a graph node's accumulated latency, the figure the graph itself delays parallel paths by (PathLatency.h).
#include "Transport/PathLatency.h"

namespace synth {

// The graph's own rule: the latest of every source (MIDI cables included), plus the node's own latency. The entry is
// stored as 0 before the sources are read, so a feedback cable counts as nothing, as it does in the graph.
int PathLatency::at(juce::AudioProcessorGraph::NodeID node) {
    if (const auto it = known_.find(node.uid); it != known_.end())
        return it->second;
    known_[node.uid] = 0;
    const auto* found = graph_.getNodeForId(node);
    if (found == nullptr)
        return 0;
    int latest = 0;
    for (const auto& cable : cables_.into(node))
        latest = juce::jmax(latest, at(cable.source.nodeID));
    const int total = juce::jmax(0, latest + found->getProcessor()->getLatencySamples());
    known_[node.uid] = total;
    return total;
}

int PathLatency::atAudioOutput() {
    using IO = juce::AudioProcessorGraph::AudioGraphIOProcessor;
    int latest = 0;
    for (const auto* node : graph_.getNodes())
        if (const auto* io = dynamic_cast<const IO*>(node->getProcessor());
            io != nullptr && io->getType() == IO::audioOutputNode)
            latest = juce::jmax(latest, at(node->nodeID));
    return latest;
}

} // namespace synth
