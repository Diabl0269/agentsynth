#pragma once

#include "AudioEngine/ConnectionIndex.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>

namespace synth {

/** An output jack that carries pitch: the node and its visible jack index (what GraphEditor::connectPorts takes). */
struct PitchSource {
    juce::AudioProcessorGraph::NodeID node;
    int visibleJack = 0;
};

/** True when a cable enters the Pitch input of `module` (any voice of it). */
bool hasPitchCable(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                   juce::AudioProcessorGraph::NodeID module);

/**
 * The Pitch source that feeds the voice chain `module` sits in: walks upstream over the audio cables into `module`
 * (breadth first, nearest first) and returns the source of the first Pitch input found on the way (an Oscillator's,
 * fed by Poly MIDI), or of the first input a Pitch output feeds (a mono Oscillator's pitch CV). `module`'s own Pitch
 * input is not looked at. Nullopt when no module upstream has a Pitch cable. Pure query, message thread only.
 */
std::optional<PitchSource> upstreamPitchSource(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                                               juce::AudioProcessorGraph::NodeID module);

/**
 * The Pitch source that plays the voices of `module`, for a module whose own audio input may not lead to one:
 * upstreamPitchSource first; then the Gate cables of its voice chain, whose source also carries pitch (an ADSR's or a
 * VCA's); then, since a Noise has nothing upstream at all, the same from each module its voices feed, nearest first.
 * Pure query, message thread only.
 */
std::optional<PitchSource> voicePitchSource(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                                            juce::AudioProcessorGraph::NodeID module);

/** The voices held down now (bit n for voice n) at the source of `module`'s Pitch cable, or without one at the Pitch
 *  source of its voice chain (voicePitchSource); nullopt without either, or when the source cannot tell. Its pitch
 * outputs stay up after a note ends. Message thread only. */
std::optional<unsigned> heldVoicesAt(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                                     juce::AudioProcessorGraph::NodeID module);

} // namespace synth
