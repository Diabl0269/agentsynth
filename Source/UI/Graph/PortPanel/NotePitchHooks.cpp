// NotePitchHooks.cpp -- see NotePitchHooks.h.
#include "NotePitchHooks.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/UpstreamPitchSource.h"
#include "PortConnector.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"

namespace synth::ui {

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
    return hooks;
}

} // namespace synth::ui
