#pragma once

#include <juce_audio_processors/juce_audio_processors.h>
#include <set>

namespace synth {

class ConnectionIndex;

/** True for a cable that carries sound into a sound input: not MIDI, not a key input, modulation, Pitch or Gate. */
bool carriesAudio(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables,
                  const juce::AudioProcessorGraph::Connection& cable);

/** The uids of the nodes whose voices the status bar may count (docs/layout/chrome.md): every node with an audio path
 *  to an Audio Output node, and every Poly MIDI module with a cable chain into such a node (it makes no audio itself).
 *  An audio path is made of signal edges (isSignalEdge) that are neither MIDI nor into a Pitch or Gate input.
 *  Cables only: bypass, mute and solo do not change it. Message thread only. */
std::set<juce::uint32> findHeardVoiceNodes(juce::AudioProcessorGraph& graph);

} // namespace synth
