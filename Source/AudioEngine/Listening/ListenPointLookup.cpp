// ListenPointLookup.cpp -- which tap stands for a channel, and for a module being edited.
// docs/architecture/channel-listening.md.
#include "ListenPointLookup.h"

#include "AudioEngine/ConnectionIndex.h"
#include "AudioEngine/HeardVoiceSources.h"
#include "Modules/ChannelStripModule.h"
#include <set>
#include <vector>

namespace synth {

namespace {
ModuleBase* listenableModuleAt(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID id) {
    const auto* node = graph.getNodeForId(id);
    return node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
}

// Stops at the first strip on each path: a send or a bus behind it is another channel's business. Master and the
// outputs need no stop of their own, since no strip comes after them.
std::set<juce::AudioProcessorGraph::NodeID> firstStripsAfter(juce::AudioProcessorGraph& graph,
                                                             const ConnectionIndex& cables,
                                                             juce::AudioProcessorGraph::NodeID start) {
    std::set<juce::AudioProcessorGraph::NodeID> strips, seen{start};
    std::vector<juce::AudioProcessorGraph::NodeID> todo{start};
    while (!todo.empty()) {
        const auto at = todo.back();
        todo.pop_back();
        for (const auto& cable : cables.outOf(at)) {
            const auto next = cable.destination.nodeID;
            if (seen.count(next) != 0 || !carriesAudio(graph, cables, cable))
                continue;
            seen.insert(next);
            if (dynamic_cast<ChannelStripModule*>(listenableModuleAt(graph, next)) != nullptr)
                strips.insert(next);
            else
                todo.push_back(next);
        }
    }
    return strips;
}
} // namespace

std::shared_ptr<ListenTap> listenTapOf(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node) {
    auto* module = listenableModuleAt(graph, node);
    return module != nullptr ? module->listenPoint().tap() : nullptr;
}

EditedListenPoint findEditedListenPoint(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables,
                                        juce::AudioProcessorGraph::NodeID module) {
    const auto strips = firstStripsAfter(graph, cables, module);
    if (strips.size() == 1)
        return {listenTapOf(graph, *strips.begin()), *strips.begin(), false};
    return {listenTapOf(graph, module), {}, true};
}

} // namespace synth
