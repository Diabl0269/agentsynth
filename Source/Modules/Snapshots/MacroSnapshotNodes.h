// MacroSnapshotNodes.h -- the hidden node behind a macro's snapshots: finding it, making it, and keeping it and the
// macros in step. See docs/modules/snapshots.md#one-map-for-a-whole-macro. Message thread only.
#pragma once

#include "MacroSet.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <set>
#include <vector>

namespace synth {

class ModuleSnapshots;
class TimelineDoc;

/** Drawn nowhere and counted nowhere: true for the node that holds a macro's snapshots. */
bool isMacroSnapshotsNode(const juce::AudioProcessor* processor) noexcept;

/** The node that holds the macro's snapshots; null while the macro has none. */
juce::AudioProcessorGraph::Node* macroSnapshotsNode(const juce::AudioProcessorGraph& graph, const MacroSet& macros,
                                                    const juce::String& macroId);
/** The macro whose snapshots `uuid` holds; empty for any other node. */
juce::String macroOfSnapshotsNode(const MacroSet& macros, const juce::String& uuid);

/** Makes the node with an empty list and reaches the macro's modules; the one it has, if any. Null for an unknown
   macro. Call inside a graph-and-macro undo record that also saves a snapshot into it: a node with an empty list goes
   at the end of the record. */
juce::AudioProcessorGraph::Node* addMacroSnapshotsNode(juce::AudioProcessorGraph& graph, MacroSet& macros,
                                                       const juce::String& macroId);
/** Every snapshot of the macro, the cables and lanes on its ring, and the node. The modules keep the knobs they rest
    at. Call inside one graph, timeline and macro undo record. False when the macro had none. */
bool removeMacroSnapshots(juce::AudioProcessorGraph& graph, TimelineDoc& doc, MacroSet& macros,
                          const juce::String& macroId);

/** The macro has a module a snapshot can hold. */
bool canSaveMacroSnapshots(const juce::AudioProcessorGraph& graph, const MacroSet& macros, const juce::String& macroId);

/** The modules inside the macro that a snapshot cannot hold: they stay on their own knobs. */
std::vector<juce::AudioProcessorGraph::NodeID>
modulesWithoutSnapshots(const juce::AudioProcessorGraph& graph, const MacroSet& macros, const juce::String& macroId);

/** The hidden nodes and the attenuverters that feed nothing else: what a model is not shown. */
std::set<juce::AudioProcessorGraph::NodeID> macroSnapshotWiring(const juce::AudioProcessorGraph& graph);

/** Gives each node its macro's name; the sync below does it too. For a rename and its undo, which change no node. */
void nameMacroSnapshotNodes(const juce::AudioProcessorGraph& graph, const MacroSet& macros);

/** Every node reaches exactly its macro's modules, and a node without a macro or without a snapshot goes. The undo
    records call it after each change, so that it is part of the same step. True if anything changed. */
bool syncMacroSnapshots(juce::AudioProcessorGraph& graph, MacroSet& macros);

} // namespace synth
