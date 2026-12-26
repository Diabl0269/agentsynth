#pragma once

#include "Modules/ChannelStripModule.h"
#include "Modules/MasterModule.h"
#include "Modules/RecordTapModule.h"
#include <juce_audio_processors/juce_audio_processors.h>

// The node lookups every mixer graph walk starts from: what a node id holds, and where a forward walk ends.
namespace synth {

/** The processor `id` holds; nullptr when the graph has no such node. */
inline juce::AudioProcessor* processorFor(const juce::AudioProcessorGraph& graph,
                                          juce::AudioProcessorGraph::NodeID id) {
    const auto* node = graph.getNodeForId(id);
    return node != nullptr ? node->getProcessor() : nullptr;
}

/** The Channel Strip `id` holds; nullptr for any other node. */
inline ChannelStripModule* stripAt(const juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID id) {
    return dynamic_cast<ChannelStripModule*>(processorFor(graph, id));
}

/** True for a node a forward walk must never expand past: the Record Tap, Master, the graph's own inputs and outputs,
 *  and a missing node. None of them is a strip, so reaching one ends a branch and never answers it. */
inline bool isReachTerminal(const juce::AudioProcessor* processor) {
    return processor == nullptr || dynamic_cast<const RecordTapModule*>(processor) != nullptr ||
           dynamic_cast<const MasterModule*>(processor) != nullptr ||
           dynamic_cast<const juce::AudioProcessorGraph::AudioGraphIOProcessor*>(processor) != nullptr;
}

} // namespace synth
