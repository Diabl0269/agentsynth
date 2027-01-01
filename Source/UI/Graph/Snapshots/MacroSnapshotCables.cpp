// MacroSnapshotCables.cpp -- see MacroSnapshotCables.h.
#include "MacroSnapshotCables.h"
#include "MacroSnapshotsHost.h"
#include "Modules/AttenuverterModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/MacroSnapshotNodes.h"
#include "SnapshotPanels.h"
#include "SnapshotsCard.h"
#include "UI/Graph/GraphEditor/GraphEditorInternal.h"
#include "UI/Graph/ModuleComponent/DualIOJackGlide.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Graph/ParameterHand.h"
#include "UI/Macros/MacroCardComponent/MacroCardHeader.h"

namespace synth::ui {

namespace {
using graph_editor_types::VisibleCable;
using Connection = juce::AudioProcessorGraph::Connection;

// From one pass over the graph: a node lookup per macro would scan it again for each.
std::unordered_map<std::uint32_t, const Macro*> snapshotNodes(GraphEditor& editor) {
    std::unordered_map<juce::String, const Macro*> byUuid;
    for (const auto& macro : editor.getMacros().getAll())
        if (macro.snapshotNode.isNotEmpty())
            byUuid.emplace(macro.snapshotNode, &macro);
    std::unordered_map<std::uint32_t, const Macro*> byNode;
    if (byUuid.empty())
        return byNode;
    for (const auto* node : SnapshotPanels::graphOf(editor).getNodes())
        if (const auto at = byUuid.find(node->properties["uuid"].toString()); at != byUuid.end())
            byNode.emplace(node->nodeID.uid, at->second);
    return byNode;
}

// An open macro shows neither the button nor the panel: the wire stops on its border, on the header line.
juce::Point<float> endOnBorder(GraphEditor& editor, const Macro& macro) {
    const auto hull = editor.getMacroController().macroHullBounds(macro.id);
    return juce::Point<int>(hull.getX(), hull.getY() + macro_card::headerCentreY(macro)).toFloat();
}

void readRouting(GraphEditor& editor, VisibleCable& cable) {
    for (const auto& routing : editor.getCachedModRoutings())
        if (routing.sourceNodeID.uid == cable.id.srcUid && routing.sourceChannelIndex == cable.id.srcPort &&
            routing.destNodeID.uid == cable.id.dstUid && routing.destChannelIndex == cable.id.dstPort &&
            routing.attenuverterNodeID.uid == cable.id.attenUid) {
            cable.activity = routing.modSignalPeak;
            cable.isBypassed = cable.id.attenUid == 0 && routing.isBypassed; // as the canvas' other cables have it
            return;
        }
}
} // namespace

void appendMacroSnapshotCables(GraphEditor& editor, std::vector<VisibleCable>& cables) {
    const auto macros = snapshotNodes(editor);
    if (macros.empty())
        return;
    auto& graph = SnapshotPanels::graphOf(editor);
    const auto connections = graph.getConnections();
    const auto add = [&](const Connection& from, const Connection& to, const Macro& macro, std::uint32_t attenuverter) {
        auto* source = graph.getNodeForId(from.source.nodeID);
        ModuleComponent* card = nullptr;
        for (auto* comp : editor.getModuleComponents())
            if (source != nullptr && comp != nullptr && comp->getModule() == source->getProcessor())
                card = comp;
        if (card == nullptr)
            return;
        int jack = from.source.channelIndex;
        if (auto* module = dynamic_cast<ModuleBase*>(source->getProcessor()))
            jack = module->mapOutputChannel(jack).visibleJackIndex;
        VisibleCable cable;
        cable.kind = attenuverter != 0 ? VisibleCable::Kind::AttenuverterChain : VisibleCable::Kind::ModRouting;
        cable.id = {from.source.nodeID.uid, from.source.channelIndex, to.destination.nodeID.uid,
                    to.destination.channelIndex, attenuverter};
        cable.p1 = DualIOJackGlide::drawnPortOnCanvas(*card, jack, false);
        cable.p2 = endOnBorder(editor, macro);
        cable.signal = CableSignal::ModCV;
        cable.sourceCategory = ::detail::categoryForNode(source);
        cable.destNodeId = cable.id.dstUid;
        cable.destChannel = cable.id.dstPort;
        cable.parkedEnd = true;
        readRouting(editor, cable);
        if (auto* node = graph.getNodeForId(juce::AudioProcessorGraph::NodeID(attenuverter)))
            if (const auto* amount = findParameterByID(node->getProcessor(), "amount"))
                cable.attenAmount = amount->getValue() * 2.0f - 1.0f;
        cables.push_back(cable);
    };
    for (const auto& to : connections) {
        const auto macro = macros.find(to.destination.nodeID.uid);
        auto* source = macro != macros.end() ? graph.getNodeForId(to.source.nodeID) : nullptr;
        if (source == nullptr || to.destination.isMIDI())
            continue;
        if (dynamic_cast<AttenuverterModule*>(source->getProcessor()) == nullptr) {
            add(to, to, *macro->second, 0);
            continue;
        }
        for (const auto& from : connections)
            if (from.destination.nodeID == to.source.nodeID)
                add(from, to, *macro->second, to.source.nodeID.uid);
    }
}

void addMacroSnapshotNodes(GraphEditor& editor, std::unordered_map<std::uint32_t, const Macro*>& foldedOver) {
    const auto& macros = editor.getMacros();
    for (const auto& [uid, macro] : snapshotNodes(editor)) {
        const Macro* folded = macro->collapsed ? macro : nullptr;
        for (const auto& id : macros.ancestorChain(macro->id)) // inner to outer
            if (const auto* at = macros.find(id); at != nullptr && at->collapsed)
                folded = at;
        if (folded != nullptr)
            foldedOver[uid] = folded;
    }
}

bool endOnMacroSnapshots(GraphEditor& editor, const Macro& macro, juce::Point<int> cardPosition, VisibleCable& cable) {
    cable.parkedEnd = false;
    auto* snapshots = MacroSnapshotsHost::snapshotsOfMacro(editor, macro.id);
    const auto* node = SnapshotPanels::graphOf(editor).getNodeForId(juce::AudioProcessorGraph::NodeID(cable.id.dstUid));
    if (snapshots == nullptr || macro.snapshotNode.isEmpty() || node == nullptr ||
        node->properties["uuid"].toString() != macro.snapshotNode)
        return false;
    if (const auto knob = snapshots->landingOnCard(cable.destChannel)) {
        cable.p2 = cardPosition.toFloat() + *knob;
        cable.landsOnKnob = true;
        return true;
    }
    const auto& button = snapshots->button();
    cable.p2 = (cardPosition + button.getPosition()).toFloat() + button.dotCentre();
    cable.parkedEnd = cable.endsOnSnapshotsButton = true;
    return true;
}

} // namespace synth::ui
