#include "StripActions.h"

#include "AppUndoManager.h"
#include "Modules/ChannelStripModule.h"

namespace synth::midi {

ChannelStripModule* stripModule(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node) {
    auto* graphNode = node == juce::AudioProcessorGraph::NodeID{} ? nullptr : graph.getNodeForId(node);
    return graphNode == nullptr ? nullptr : dynamic_cast<ChannelStripModule*>(graphNode->getProcessor());
}

juce::RangedAudioParameter* stripParameter(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node,
                                           const juce::String& paramId) {
    auto* strip = stripModule(graph, node);
    return strip == nullptr ? nullptr : findParameterByID(strip, paramId);
}

// The column's own toggle: one undo bracket around setMuted, as MixerColumnComponent does.
void toggleStripMute(juce::AudioProcessorGraph& graph, AppUndoManager* undo, juce::AudioProcessorGraph::NodeID node) {
    auto* strip = stripModule(graph, node);
    auto* muted = stripParameter(graph, node, "muted");
    if (strip == nullptr || muted == nullptr)
        return;
    if (undo != nullptr)
        undo->captureBeforeState(graph);
    strip->setMuted(muted->getValue() < 0.5f);
    if (undo != nullptr)
        undo->pushSnapshotFromCapture(graph);
}

} // namespace synth::midi
