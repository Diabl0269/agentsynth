// MixerChainAdd.cpp -- the add's target and its splice, on MixerModel's Core primitives.
#include "MixerChainAdd.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerSends/MixerBusHead.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Modules/ModuleBase.h"
#include "UI/Graph/CableColour.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/InsertGap/InsertGapKeyboard.h"
#include <algorithm>

namespace synth::ui {

namespace {
using ChainNodeID = juce::AudioProcessorGraph::NodeID;
using EntryKind = synth::MixerInsertEntry::Kind;

bool isNode(ChainNodeID id) { return id != ChainNodeID{}; }

juce::String moduleUuid(juce::AudioProcessorGraph& graph, ChainNodeID id) {
    auto* node = graph.getNodeForId(id);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    return module != nullptr ? juce::String(module->getNodeUuid()) : juce::String();
}
} // namespace

ChainNodeID moduleWithUuid(juce::AudioProcessorGraph& graph, const juce::String& uuid) {
    for (auto* node : graph.getNodes())
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
            if (uuid.isNotEmpty() && juce::String(module->getNodeUuid()) == uuid)
                return node->nodeID;
    return {};
}

bool cablesStraightInto(juce::AudioProcessorGraph& graph, ChainNodeID from, ChainNodeID to) {
    const auto connections = graph.getConnections();
    return std::any_of(connections.begin(), connections.end(), [&](const auto& c) {
        return c.source.nodeID == from && c.destination.nodeID == to && isSignalEdge(graph, connections, c);
    });
}

MixerChain chainOf(const synth::MixerColumn& column) {
    const bool master = column.kind == synth::MixerColumn::Kind::Master;
    return {column.inserts, column.sourceNodeId, master ? column.chainEndNodeId : column.nodeId,
            column.insertChainIsLinear || column.insertChainHasSplits};
}

// A dry path is the fork's own cable to the merge, so its row stands for the fork.
std::vector<ChainNodeID> nodesOfSplit(juce::AudioProcessorGraph& graph,
                                      const std::vector<synth::MixerInsertEntry>& entries, int splitEntry) {
    std::vector<ChainNodeID> nodes;
    if (splitEntry < 0 || splitEntry >= (int)entries.size())
        return nodes;
    const auto push = [&nodes](ChainNodeID id) {
        if (isNode(id) && std::find(nodes.begin(), nodes.end(), id) == nodes.end())
            nodes.push_back(id);
    };
    const auto& split = entries[(size_t)splitEntry];
    push(moduleWithUuid(graph, split.uuid));
    for (size_t i = (size_t)splitEntry + 1; i < entries.size() && entries[i].depth > split.depth; ++i)
        push(entries[i].kind == EntryKind::Module ? entries[i].nodeId : moduleWithUuid(graph, entries[i].uuid));
    return nodes;
}

std::optional<MixerAddTarget> addAfterSplit(juce::AudioProcessorGraph& graph,
                                            const std::vector<synth::MixerInsertEntry>& entries, int splitEntry,
                                            ChainNodeID end) {
    if (splitEntry < 0 || splitEntry >= (int)entries.size() || entries[(size_t)splitEntry].kind != EntryKind::Split)
        return std::nullopt;
    const auto region = nodesOfSplit(graph, entries, splitEntry);
    const auto exits = synth::liveExitsOf(graph, region, end);
    if (region.empty() || exits.size() != 1) // a split's paths meet at one node
        return std::nullopt;
    // The card anchors on a path's last module, the fork only when every path is dry.
    for (size_t i = 0; i < region.size(); ++i) {
        const auto node = region[(i + 1) % region.size()];
        if (cablesStraightInto(graph, node, exits.front())) {
            MixerAddTarget target(node, exits.front());
            target.behindPaths = true;
            target.acrossPredecessors = region;
            target.acrossSuccessors = exits;
            return target;
        }
    }
    return std::nullopt;
}

// A chain whose last top-level row is a split meets the strip on several cables: the add then goes across all of them,
// so the merged paths run through it. A bus has no source to add after, so an empty chain adds in front of the strip.
std::optional<MixerAddTarget> addAtEnd(juce::AudioProcessorGraph* graph, const MixerChain& chain) {
    if (!chain.editable || !isNode(chain.end))
        return std::nullopt;
    for (int i = (int)chain.entries.size() - 1; i >= 0; --i) {
        const auto& entry = chain.entries[(size_t)i];
        if (entry.depth != 0)
            continue;
        if (entry.kind == EntryKind::Split)
            return graph != nullptr ? addAfterSplit(*graph, chain.entries, i, chain.end) : std::nullopt;
        return entry.kind == EntryKind::Module ? std::optional(MixerAddTarget(entry.nodeId, chain.end)) : std::nullopt;
    }
    if (isNode(chain.source))
        return MixerAddTarget(chain.source, chain.end);
    if (graph == nullptr || !synth::isBusStrip(*graph, chain.end))
        return std::nullopt;
    MixerAddTarget target(chain.end, chain.end);
    target.busHead = true;
    return target;
}

ChainNodeID addToChain(GraphEditor& editor, AppUndoManager& undo, synth::MacroSet& macros, const MixerChain& chain,
                       const juce::String& type, const MixerAddTarget& target,
                       const std::function<void(ChainNodeID)>& spliced) {
    auto& graph = editor.getAudioEngine().getGraph();
    const auto predecessor = target.predecessor;
    const auto successor =
        isNode(target.successor) ? target.successor : synth::soleSignalNeighbour(graph, predecessor, false, chain.end);
    if (!chain.editable || !isNode(predecessor) || !isNode(successor) ||
        (!target.busHead && !target.isAcross() && !cablesStraightInto(graph, predecessor, successor)))
        return {};
    // Right after the track source it joins the macro of what follows, so a boxed chain's box keeps covering all of it.
    const auto neighbour = target.busHead ? chain.end : predecessor == chain.source ? successor : predecessor;
    const auto neighbourUuid = moduleUuid(graph, neighbour);
    return synth::insertModuleAfterNode(
        editor, undo, macros, type, predecessor,
        [&](ChainNodeID node) {
            const bool wired = target.busHead      ? synth::spliceInBusHead(graph, chain.end, node)
                               : target.isAcross() ? synth::spliceInInsertAcross(graph, target.acrossPredecessors,
                                                                                 target.acrossSuccessors, node)
                                                   : synth::spliceInInsert(graph, predecessor, successor, node);
            if (!wired)
                return false;
            const auto uuid = moduleUuid(graph, node);
            if (macros.findByMember(uuid) == nullptr)
                if (const auto* neighbourMacro = macros.findByMember(neighbourUuid))
                    macros.addMember(neighbourMacro->id, uuid);
            if (spliced)
                spliced(node);
            return true;
        },
        // The first insert of an empty bus feeds the strip, so its card trades places with the strip's card and the
        // signal reads left to right on the canvas.
        [&editor, strip = chain.end, busHead = target.busHead](ChainNodeID node) {
            if (busHead)
                synth::followReorderOnCanvas(editor, {strip, node}, {node, strip});
        });
}

} // namespace synth::ui
