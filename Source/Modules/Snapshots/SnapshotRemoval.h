// SnapshotRemoval.h -- taking a module's snapshots away together with what drove their ring.
#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {
class ModuleSnapshots;
class TimelineDoc;

/** Removes the cables into `nodeId`'s Snap inputs and into a Pitch input it has only for its snapshots. */
void removeSnapshotCables(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId,
                          const ModuleSnapshots& snapshots);

/** Removes every snapshot of `nodeId`, the cables into its Snap inputs and the lanes on its Snap parameters. Call
    inside one graph-and-timeline undo record. False when the module had no snapshots. */
bool removeAllSnapshots(juce::AudioProcessorGraph& graph, TimelineDoc& doc, juce::AudioProcessorGraph::NodeID nodeId);

} // namespace synth
