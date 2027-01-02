// PortConnectorNotePitch.cpp -- the Pitch cable of a module whose notes go to shapes or snapshots of their own (a
// Custom Filter's per-note mode, or a module's snapshots) and that needs one to tell them apart. It is made on the one
// event that gives the module a Pitch source, a cable from PortConnector::connectJacks that completes its voice chain,
// by the path of a hand-drawn cable. Never on a project load and never for a cable the person deleted: only a module
// that had no source before the new cable and has one after it qualifies. docs/layout/cables.md#per-note-pitch-cable.

#include "PortConnector.h"

#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/UpstreamPitchSource.h"
#include "Modules/FilterModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace synth::ui {

using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {
/** The Custom type is a map of its own, and its notes are not the snapshots'. */
FilterModule* customFilter(juce::AudioProcessor* module) {
    auto* filter = dynamic_cast<FilterModule*>(module);
    return filter != nullptr && filter->getCurrentFilterType() == FilterModule::kCustomTypeIndex ? filter : nullptr;
}

bool wantsPitchCable(juce::AudioProcessor* processor) {
    if (auto* filter = customFilter(processor)) {
        const auto mode = filter->getCustomPerNote().mode;
        return mode == MorphPerNote::Mode::ByHand || mode == MorphPerNote::Mode::ByPitch;
    }
    auto* module = dynamic_cast<ModuleBase*>(processor);
    const auto* snapshots = module != nullptr ? module->getSnapshots() : nullptr;
    return snapshots != nullptr && snapshots->isBlending() && snapshots->canPlayPerNote() &&
           snapshotNotesNeedPitch(module->getModuleType(), snapshots->perNote());
}

/** The first jack of `module` that takes pitch, or -1. */
int pitchJackOf(const ModuleBase& module) {
    for (int ch = 0; ch < module.getTotalNumInputChannels(); ++ch)
        if (const auto port = module.mapInputChannel(ch); port.role == PortRole::Pitch && port.isPolyGroupHead)
            return port.visibleJackIndex;
    return -1;
}
} // namespace

std::optional<synth::PitchSource> PortConnector::notePitchSource(GraphEditor& editor,
                                                                 const synth::ConnectionIndex& cables, NodeID module) {
    auto& graph = editor.audioEngine.getGraph();
    auto* node = graph.getNodeForId(module);
    if (node == nullptr)
        return std::nullopt;
    return customFilter(node->getProcessor()) != nullptr ? synth::upstreamPitchSource(cables, graph, module)
                                                         : synth::voicePitchSource(cables, graph, module);
}

bool PortConnector::connectNotePitch(GraphEditor& editor, NodeID moduleId) {
    auto& graph = editor.audioEngine.getGraph();
    auto* node = graph.getNodeForId(moduleId);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    const int pitchJack = module != nullptr ? pitchJackOf(*module) : -1;
    if (pitchJack < 0)
        return false;
    const synth::ConnectionIndex cables(graph);
    if (synth::hasPitchCable(cables, graph, moduleId))
        return false;
    const auto source = notePitchSource(editor, cables, moduleId);
    if (!source)
        return false;
    editor.connectPorts(source->node, source->visibleJack, moduleId, pitchJack, false, false);
    return true;
}

std::vector<NodeID> PortConnector::modulesWaitingForPitch(GraphEditor& editor) {
    auto& graph = editor.audioEngine.getGraph();
    std::vector<NodeID> waiting;
    std::optional<synth::ConnectionIndex> cables;
    for (auto* node : graph.getNodes()) {
        if (!wantsPitchCable(node->getProcessor()))
            continue;
        if (!cables)
            cables.emplace(graph);
        if (!synth::hasPitchCable(*cables, graph, node->nodeID) && !notePitchSource(editor, *cables, node->nodeID))
            waiting.push_back(node->nodeID);
    }
    return waiting;
}

bool PortConnector::cableModulesNowFed(GraphEditor& editor, const std::vector<NodeID>& waiting, bool recordUndo) {
    auto& graph = editor.audioEngine.getGraph();
    std::vector<NodeID> fed;
    {
        const synth::ConnectionIndex cables(graph);
        for (const auto id : waiting)
            if (!synth::hasPitchCable(cables, graph, id) && notePitchSource(editor, cables, id))
                fed.push_back(id);
    }
    if (fed.empty())
        return false; // nothing to record: no empty undo step
    const auto cableAll = [&] {
        for (const auto id : fed)
            connectNotePitch(editor, id);
    };
    if (recordUndo && editor.undoManager)
        editor.undoManager->recordStructuralChange(graph, cableAll);
    else
        cableAll();
    editor.notifyModuleContentChanged();
    return true;
}

} // namespace synth::ui
