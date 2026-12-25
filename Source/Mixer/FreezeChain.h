#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

namespace synth {

/** What freezing one track would switch off and feed (docs/timeline/freeze.md#which-tracks-can-freeze). Pure: a graph
 *  and the doc in, an answer out; nothing is changed. */
struct FreezeChain {
    juce::AudioProcessorGraph::NodeID strip; // the channel strip the track plays into
    juce::String stripUuid;
    /** Every node upstream of the strip: the track's source, its instrument and inserts. Empty when `problem` is set.
     */
    std::vector<juce::AudioProcessorGraph::NodeID> nodes;
    /** Why the track cannot freeze, in a short plain sentence for the status bar; empty when it can. */
    juce::String problem;

    bool ok() const noexcept { return problem.isEmpty(); }
};

/** A track freezes when its chain belongs to it alone: it reaches a channel strip (not a bus) that no other track
 *  feeds, nothing in the chain also feeds something else, and nothing in it listens to a sidechain key from outside. */
FreezeChain resolveFreezeChain(juce::AudioProcessorGraph& graph, const TimelineDoc& doc, TrackId track);

} // namespace synth
