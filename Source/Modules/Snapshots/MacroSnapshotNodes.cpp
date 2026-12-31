#include "MacroSnapshotNodes.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/ConnectionIndex.h"
#include "AudioEngine/MacroSnapshotLatch.h"
#include "MacroPortRepair.h"
#include "MacroSnapshots.h"
#include "MacroSnapshotsModule.h"
#include "SnapshotRemoval.h"
#include <algorithm>
#include <map>
#include <set>

namespace synth {

namespace {

using Node = juce::AudioProcessorGraph::Node;

juce::String uuidOf(const Node& node) { return node.properties["uuid"].toString(); }

Node* nodeWithUuid(const juce::AudioProcessorGraph& graph, const juce::String& uuid) {
    if (uuid.isNotEmpty())
        for (auto* node : graph.getNodes())
            if (uuidOf(*node) == uuid)
                return node;
    return nullptr;
}

// The macro's own modules and those of the macros inside it, whose own maps count as one module each (their Snap X, Y
// and Z are what the outer map moves).
std::set<juce::String> reachOf(const MacroSet& macros, const juce::String& macroId) {
    auto reach = macros.descendantMembers(macroId);
    for (const auto& macro : macros.getAll()) {
        const auto chain = macros.ancestorChain(macro.id);
        if (macro.snapshotNode.isNotEmpty() && std::find(chain.begin(), chain.end(), macroId) != chain.end())
            reach.insert(macro.snapshotNode);
    }
    return reach;
}

std::vector<juce::String> membersOf(const juce::AudioProcessorGraph& graph, const MacroSet& macros,
                                    const juce::String& macroId) {
    const auto reach = reachOf(macros, macroId);
    std::set<juce::String> members; // sorted, so the same macro always saves the same text
    for (const auto* node : graph.getNodes())
        if (const auto uuid = uuidOf(*node); reach.count(uuid) != 0 && snapshotsOf(node->getProcessor()) != nullptr)
            members.insert(uuid);
    return {members.begin(), members.end()};
}

} // namespace

bool isMacroSnapshotsNode(const juce::AudioProcessor* processor) noexcept {
    return dynamic_cast<const MacroSnapshotsModule*>(processor) != nullptr;
}

Node* macroSnapshotsNode(const juce::AudioProcessorGraph& graph, const MacroSet& macros, const juce::String& macroId) {
    const auto* macro = macros.find(macroId);
    auto* node = macro != nullptr ? nodeWithUuid(graph, macro->snapshotNode) : nullptr;
    return node != nullptr && isMacroSnapshotsNode(node->getProcessor()) ? node : nullptr;
}

juce::String macroOfSnapshotsNode(const MacroSet& macros, const juce::String& uuid) {
    if (uuid.isNotEmpty())
        for (const auto& macro : macros.getAll())
            if (macro.snapshotNode == uuid)
                return macro.id;
    return {};
}

Node* addMacroSnapshotsNode(juce::AudioProcessorGraph& graph, MacroSet& macros, const juce::String& macroId) {
    if (auto* existing = macroSnapshotsNode(graph, macros, macroId))
        return existing;
    auto* macro = macros.find(macroId);
    if (macro == nullptr)
        return nullptr;
    const auto node = graph.addNode(std::make_unique<MacroSnapshotsModule>());
    if (node == nullptr)
        return nullptr;
    macro->snapshotNode = AIStateMapper::ensureNodeUuid(node.get());
    snapshotsOf(node->getProcessor())->macro()->setMembers(membersOf(graph, macros, macroId));
    linkMacroSnapshots(graph);
    return node.get();
}

bool removeMacroSnapshots(juce::AudioProcessorGraph& graph, TimelineDoc& doc, MacroSet& macros,
                          const juce::String& macroId) {
    const auto* node = macroSnapshotsNode(graph, macros, macroId);
    if (node == nullptr)
        return false;
    removeAllSnapshots(graph, doc, node->nodeID);
    syncMacroSnapshots(graph, macros);
    return true;
}

bool canSaveMacroSnapshots(const juce::AudioProcessorGraph& graph, const MacroSet& macros,
                           const juce::String& macroId) {
    return !membersOf(graph, macros, macroId).empty();
}

std::vector<juce::AudioProcessorGraph::NodeID>
modulesWithoutSnapshots(const juce::AudioProcessorGraph& graph, const MacroSet& macros, const juce::String& macroId) {
    const auto reach = reachOf(macros, macroId);
    std::vector<juce::AudioProcessorGraph::NodeID> out;
    for (const auto* node : graph.getNodes()) {
        const auto* processor = node->getProcessor();
        if (reach.count(uuidOf(*node)) != 0 && snapshotsOf(processor) == nullptr && !isMacroPortModule(processor))
            out.push_back(node->nodeID);
    }
    return out;
}

std::set<juce::AudioProcessorGraph::NodeID> macroSnapshotWiring(const juce::AudioProcessorGraph& graph) {
    std::set<juce::AudioProcessorGraph::NodeID> hidden;
    for (const auto* node : graph.getNodes())
        if (isMacroSnapshotsNode(node->getProcessor()))
            hidden.insert(node->nodeID);
    if (hidden.empty())
        return hidden;
    const ConnectionIndex cables(graph);
    auto wiring = hidden;
    for (const auto id : hidden)
        for (const auto& cable : cables.into(id)) {
            const auto from = cable.source.nodeID;
            const auto* node = graph.getNodeForId(from);
            const auto* module = node != nullptr ? dynamic_cast<const ModuleBase*>(node->getProcessor()) : nullptr;
            const auto out = cables.outOf(from);
            if (module != nullptr && module->getModuleType() == ModuleType::Attenuverter &&
                std::all_of(out.begin(), out.end(), [&](const auto& c) { return hidden.count(c.destination.nodeID); }))
                wiring.insert(from);
        }
    return wiring;
}

void nameMacroSnapshotNodes(const juce::AudioProcessorGraph& graph, const MacroSet& macros) {
    for (const auto* node : graph.getNodes())
        if (auto* module = dynamic_cast<MacroSnapshotsModule*>(node->getProcessor()))
            if (const auto* macro = macros.find(macroOfSnapshotsNode(macros, uuidOf(*node))))
                module->setMacroName(macro->name);
}

// The list is emptied before its node goes, so the modules take back the knobs they rest at inside this same step.
bool syncMacroSnapshots(juce::AudioProcessorGraph& graph, MacroSet& macros) {
    std::map<juce::String, juce::AudioProcessorGraph::NodeID> nodes;
    std::vector<juce::AudioProcessorGraph::NodeID> gone;
    for (const auto* node : graph.getNodes()) {
        if (!isMacroSnapshotsNode(node->getProcessor()))
            continue;
        if (snapshotsOf(node->getProcessor())->isEmpty() || macroOfSnapshotsNode(macros, uuidOf(*node)).isEmpty())
            gone.push_back(node->nodeID);
        else
            nodes[uuidOf(*node)] = node->nodeID;
    }
    bool changed = macros.retainSnapshotNodes([&nodes](const auto& uuid) { return nodes.count(uuid) != 0; });
    for (const auto id : gone) {
        auto& snapshots = *snapshotsOf(graph.getNodeForId(id)->getProcessor());
        removeSnapshotCables(graph, id, snapshots);
        snapshots.setList({});
        graph.removeNode(id);
        changed = true;
    }
    for (const auto& [uuid, id] : nodes) {
        auto& macro = *snapshotsOf(graph.getNodeForId(id)->getProcessor())->macro();
        const auto members = membersOf(graph, macros, macroOfSnapshotsNode(macros, uuid));
        changed = changed || members != macro.members();
        macro.setMembers(members);
    }
    nameMacroSnapshotNodes(graph, macros);
    if (changed || !nodes.empty())
        linkMacroSnapshots(graph);
    if (changed)
        graph.sendChangeMessage(); // macros alone may have changed, which no node or cable tells the engine
    return changed;
}

} // namespace synth
