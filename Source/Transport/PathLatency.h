#pragma once

#include "AudioEngine/ConnectionIndex.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <unordered_map>

namespace synth {

/** How late each node's output is against the transport: the latency reported along its longest input path plus its
 *  own, which is what the graph compensates by where paths meet. A tap inside the graph sits before that meeting
 *  point, so whoever writes one takes this off. A snapshot of the cables and latencies: build it after the graph was
 *  prepared at the rate it renders at. Message thread only. */
class PathLatency {
public:
    explicit PathLatency(const juce::AudioProcessorGraph& graph)
        : graph_(graph)
        , cables_(graph) {}

    /** In samples; 0 for an unknown node. */
    int at(juce::AudioProcessorGraph::NodeID node);
    /** The audio output's, so the delay of the whole mix; 0 without an audio output. */
    int atAudioOutput();

private:
    const juce::AudioProcessorGraph& graph_;
    ConnectionIndex cables_;
    std::unordered_map<juce::uint32, int> known_;
};

} // namespace synth
