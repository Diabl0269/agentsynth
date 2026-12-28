// MixerChainAdd.h -- where a module can join a mixer channel's insert chain and how it is cabled in
// (docs/mixer/mixer.md#adding-an-insert). The mixer's insert list and the EQ list's Add EQ share it.
#pragma once

#include "Mixer/MixerModel/MixerModel.h"
#include "MixerInsertList.h"
#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <optional>
#include <vector>

class AppUndoManager;
class GraphEditor;

namespace synth::ui {

/** The modules of a channel in signal order, the node ahead of the first (invalid when there is none) and the one the
 *  last feeds: the strip, or on the master what follows its chain. */
struct MixerChain {
    std::vector<synth::MixerInsertEntry> entries;
    juce::AudioProcessorGraph::NodeID source;
    juce::AudioProcessorGraph::NodeID end;
    bool editable = false; // a branch or a shared module makes the chain read-only
};

/** The chain `column` shows. */
MixerChain chainOf(const synth::MixerColumn& column);

/** The add behind the paths of the split at `splitEntry`; empty when a cable is missing. */
std::optional<MixerAddTarget> addAfterSplit(juce::AudioProcessorGraph& graph,
                                            const std::vector<synth::MixerInsertEntry>& entries, int splitEntry,
                                            juce::AudioProcessorGraph::NodeID end);
/** Every node of that split's paths, plus the one that feeds them. */
std::vector<juce::AudioProcessorGraph::NodeID>
nodesOfSplit(juce::AudioProcessorGraph& graph, const std::vector<synth::MixerInsertEntry>& entries, int splitEntry);

/** The end of the chain: after its last module, behind the paths it ends in, or right after its source. Empty when the
 *  chain takes none there; without a `graph` also behind paths and on an empty bus. */
std::optional<MixerAddTarget> addAtEnd(juce::AudioProcessorGraph* graph, const MixerChain& chain);

/** Makes library module `type`, cables it in at `target` and puts its card on the canvas, all as one undo step. The new
 *  module joins its neighbour's macro. `spliced` runs inside the step, before the canvas follows. Returns the new
 *  node, or an invalid id when nothing was added. The edit can rebuild the mixer and free the caller. */
juce::AudioProcessorGraph::NodeID
addToChain(GraphEditor& editor, AppUndoManager& undo, synth::MacroSet& macros, const MixerChain& chain,
           const juce::String& type, const MixerAddTarget& target,
           const std::function<void(juce::AudioProcessorGraph::NodeID)>& spliced = {});

/** True when `from` cables straight into `to` with sound: the one place an add can splice in. */
bool cablesStraightInto(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID from,
                        juce::AudioProcessorGraph::NodeID to);
/** The module whose own uuid is `uuid`; invalid when there is none. */
juce::AudioProcessorGraph::NodeID moduleWithUuid(juce::AudioProcessorGraph& graph, const juce::String& uuid);

} // namespace synth::ui
