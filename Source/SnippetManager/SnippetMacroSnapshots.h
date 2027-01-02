// SnippetMacroSnapshots.h -- a macro's snapshots in a snippet: the hidden node travels as one more node, and the
// modules its map holds values for are named by their ids in the snippet, so a copy's map moves the copy's modules.
#pragma once

#include "MacroSet.h"
#include <juce_audio_processors/juce_audio_processors.h>
#include <map>
#include <set>

namespace synth::snippet_detail {

/** Adds to `keep` the hidden node of every macro that is in it whole. */
void keepMacroSnapshotNodes(const juce::AudioProcessorGraph& graph, const MacroSet& macros, std::set<int>& keep);

/** True for a node entry that is no module of the user's. */
bool isMacroSnapshotsEntry(const juce::var& node);

/** `snapshots` (a node's kSnapshotsNodeKey) of the live node `type`, its uuids turned into the ids in `idForUuid`. */
juce::var snapshotsForSnippet(const juce::var& type, const juce::var& snapshots,
                              const std::map<juce::String, int>& idForUuid);
std::map<juce::String, int> snippetIdsByUuid(const juce::AudioProcessorGraph& graph, const std::set<int>& keep);

/** Renumbers, through an insert's `idMap`, the modules that the hidden nodes among `nodes` name. */
void renumberMacroSnapshots(juce::Array<juce::var>& nodes, const std::map<int, int>& idMap);

/** The live uuid of the hidden node the prepared macro entry names, its map now holding the inserted modules' uuids;
    empty without one. */
juce::String restoreMacroSnapshotNode(const juce::DynamicObject& macroEntry,
                                      const std::map<int, juce::AudioProcessorGraph::NodeID>& idMap,
                                      juce::AudioProcessorGraph& graph);

/** After an insert: takes away the hidden nodes that were not there `before` and that none of `macros` names. */
void dropUnclaimedSnapshotNodes(const std::set<juce::uint32>& before, const std::vector<Macro>* macros,
                                juce::AudioProcessorGraph& graph);

} // namespace synth::snippet_detail
