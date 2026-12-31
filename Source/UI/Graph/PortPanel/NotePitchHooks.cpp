// NotePitchHooks.cpp -- see NotePitchHooks.h.
#include "NotePitchHooks.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/UpstreamPitchSource.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "PortConnector.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace synth::ui {

namespace {
bool hasCableInto(const ConnectionIndex& cables, juce::AudioProcessorGraph::NodeID node, int channel) {
    for (const auto& cable : cables.into(node))
        if (cable.destination.channelIndex == channel)
            return true;
    return false;
}
} // namespace

PitchHooks notePitchHooks(GraphEditor& editor, juce::AudioProcessorGraph::NodeID module) {
    PitchHooks hooks;
    hooks.state = [&editor, module] {
        const auto& graph = editor.getAudioEngine().getGraph();
        const synth::ConnectionIndex cables(graph);
        if (synth::hasPitchCable(cables, graph, module))
            return PitchInput::Connected;
        return PortConnector::notePitchSource(editor, cables, module) ? PitchInput::Missing
                                                                      : PitchInput::MissingNoSource;
    };
    hooks.connect = [&editor, module] {
        if (PortConnector::connectNotePitch(editor, module))
            editor.notifyModuleContentChanged();
    };
    hooks.held = [&editor, module]() -> std::optional<unsigned> {
        const auto& graph = editor.getAudioEngine().getGraph();
        const auto* node = graph.getNodeForId(module);
        const auto* base = node != nullptr ? dynamic_cast<const ModuleBase*>(node->getProcessor()) : nullptr;
        if (base == nullptr)
            return std::nullopt;
        const synth::ConnectionIndex cables(graph);
        const auto ports = synth::snapshotVoicePortsFor(base->getModuleType());
        if (ports && ports->gate >= 0 && hasCableInto(cables, module, ports->gate))
            return std::nullopt; // its Gate says when a note ends, release and all
        return synth::heldVoicesAt(cables, graph, module);
    };
    return hooks;
}

} // namespace synth::ui
