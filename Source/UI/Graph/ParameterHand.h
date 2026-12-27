#pragma once

#include "Modules/ModuleBase.h"

#include <juce_audio_processors/juce_audio_processors.h>
#include <memory>

namespace synth::ui {

/** A hand on a parameter, from now until the returned handle is let go: the parameter gesture automation record listens
 *  for, for a control that writes the parameter without a slider attachment. Null when the node or parameter is gone.
 *  A parameter must be held once at a time. */
inline std::shared_ptr<void> holdParameter(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                                           const juce::String& paramId) {
    juce::AudioProcessorGraph::Node::Ptr node = graph.getNodeForId(nodeId);
    auto* param = node != nullptr ? findParameterByID(node->getProcessor(), paramId) : nullptr;
    if (param == nullptr)
        return {};
    param->beginChangeGesture();
    // The node is kept alive with the gesture, so a routing removed mid-drag still ends it safely.
    return std::shared_ptr<void>(param, [node, param](void*) { param->endChangeGesture(); });
}

} // namespace synth::ui
