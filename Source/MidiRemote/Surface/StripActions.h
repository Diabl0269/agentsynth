#pragma once

// What a protocol surface does to one mixer strip, through the same paths the mixer's own controls use.

#include <juce_audio_processors/juce_audio_processors.h>

class AppUndoManager;
class ChannelStripModule;

namespace synth::midi {

/** Null when the node is gone or is not a channel strip. */
ChannelStripModule* stripModule(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node);
juce::RangedAudioParameter* stripParameter(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node,
                                           const juce::String& paramId);
/** One undo step, as a click on the column's Mute. `undo` may be null. */
void toggleStripMute(juce::AudioProcessorGraph& graph, AppUndoManager* undo, juce::AudioProcessorGraph::NodeID node);

} // namespace synth::midi
