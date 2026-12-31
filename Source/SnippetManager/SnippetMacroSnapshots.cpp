#include "SnippetMacroSnapshots.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include "Modules/Snapshots/SnapshotRemoval.h"
#include <algorithm>

namespace synth::snippet_detail {

namespace {
constexpr const char* kType = "Macro Snapshots";
}

std::map<juce::String, int> snippetIdsByUuid(const juce::AudioProcessorGraph& graph, const std::set<int>& keep) {
    std::map<juce::String, int> ids;
    for (const auto* node : graph.getNodes())
        if (const auto uuid = node->properties["uuid"].toString();
            uuid.isNotEmpty() && keep.count((int)node->nodeID.uid) != 0)
            ids[uuid] = (int)node->nodeID.uid;
    return ids;
}

// The rule captureMacros has: a macro is copied only when all of it is selected, and its map only with it.
void keepMacroSnapshotNodes(const juce::AudioProcessorGraph& graph, const MacroSet& macros, std::set<int>& keep) {
    const auto selected = snippetIdsByUuid(graph, keep);
    for (const auto& macro : macros.getAll()) {
        const auto* node = macroSnapshotsNode(graph, macros, macro.id);
        const auto everyone = node != nullptr ? macros.descendantMembers(macro.id) : std::set<juce::String>();
        if (!everyone.empty() &&
            std::all_of(everyone.begin(), everyone.end(), [&](const auto& uuid) { return selected.count(uuid) != 0; }))
            keep.insert((int)node->nodeID.uid);
    }
}

bool isMacroSnapshotsEntry(const juce::var& node) { return node.getProperty("type", {}).toString() == kType; }

juce::var snapshotsForSnippet(const juce::var& type, const juce::var& snapshots,
                              const std::map<juce::String, int>& idForUuid) {
    if (type.toString() != kType)
        return snapshots;
    return MacroSnapshots::withRenamedMembers(snapshots, [&idForUuid](const juce::String& uuid) {
        const auto id = idForUuid.find(uuid);
        return id != idForUuid.end() ? juce::String(id->second) : juce::String();
    });
}

void renumberMacroSnapshots(juce::Array<juce::var>& nodes, const std::map<int, int>& idMap) {
    for (auto& node : nodes) {
        auto* entry = node.getDynamicObject();
        if (entry == nullptr || !isMacroSnapshotsEntry(node))
            continue;
        const auto rename = [&idMap](const juce::String& id) {
            const auto now = idMap.find(id.getIntValue());
            return now != idMap.end() ? juce::String(now->second) : juce::String();
        };
        const auto renamed = MacroSnapshots::withRenamedMembers(entry->getProperty(kSnapshotsNodeKey), rename);
        entry->setProperty(kSnapshotsNodeKey, renamed);
    }
}

juce::String restoreMacroSnapshotNode(const juce::DynamicObject& macroEntry,
                                      const std::map<int, juce::AudioProcessorGraph::NodeID>& idMap,
                                      juce::AudioProcessorGraph& graph) {
    const auto liveNode = [&](int id) {
        const auto live = idMap.find(id);
        return live != idMap.end() ? graph.getNodeForId(live->second) : nullptr;
    };
    if (!macroEntry.hasProperty("snapshotNode"))
        return {};
    auto* node = liveNode((int)macroEntry.getProperty("snapshotNode"));
    if (node == nullptr || !isMacroSnapshotsNode(node->getProcessor()))
        return {};
    auto& snapshots = *snapshotsOf(node->getProcessor());
    snapshots.fromVar(MacroSnapshots::withRenamedMembers(snapshots.toVar(), [&](const juce::String& id) {
        auto* member = liveNode(id.getIntValue());
        return member != nullptr ? AIStateMapper::ensureNodeUuid(member) : juce::String();
    }));
    for (const char* place : {"x", "y"})
        node->properties.remove(place); // it is on no canvas
    return AIStateMapper::ensureNodeUuid(node);
}

void dropUnclaimedSnapshotNodes(const std::set<juce::uint32>& before, const std::vector<Macro>* macros,
                                juce::AudioProcessorGraph& graph) {
    std::vector<juce::AudioProcessorGraph::Node::Ptr> added;
    for (auto* node : graph.getNodes())
        if (before.count(node->nodeID.uid) == 0 && isMacroSnapshotsNode(node->getProcessor()))
            added.push_back(node);
    for (const auto& node : added) {
        const auto uuid = node->properties["uuid"].toString();
        if (macros != nullptr && uuid.isNotEmpty() &&
            std::any_of(macros->begin(), macros->end(), [&uuid](const auto& m) { return m.snapshotNode == uuid; }))
            continue;
        removeSnapshotCables(graph, node->nodeID, *snapshotsOf(node->getProcessor()));
        graph.removeNode(node->nodeID);
    }
}

} // namespace synth::snippet_detail
