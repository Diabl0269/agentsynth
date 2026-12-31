#include "DrumKitClipLinks.h"
#include "Mixer/ChannelFlows/ChannelFlows.h" // findMidiNodesReachedFrom
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/TimelineMidiSourceModule.h"
#include <algorithm>

namespace synth {

namespace {
bool hasDrumKit(const juce::AudioProcessorGraph& graph) {
    const auto& nodes = graph.getNodes();
    return std::any_of(nodes.begin(), nodes.end(), [](const auto* node) {
        return node != nullptr && dynamic_cast<const DrumKitModule*>(node->getProcessor()) != nullptr;
    });
}
} // namespace

std::vector<DrumKitModule*> drumKitsPlayedBy(juce::AudioProcessorGraph& graph,
                                             juce::AudioProcessorGraph::NodeID trackIn) {
    std::vector<DrumKitModule*> kits;
    for (const auto& leg : findMidiNodesReachedFrom(graph, trackIn)) {
        auto* node = graph.getNodeForId(leg.node);
        auto* kit = node != nullptr ? dynamic_cast<DrumKitModule*>(node->getProcessor()) : nullptr;
        if (kit != nullptr && std::find(kits.begin(), kits.end(), kit) == kits.end())
            kits.push_back(kit);
    }
    return kits;
}

std::set<juce::String> tracksPlayingDrumKits(juce::AudioProcessorGraph& graph) {
    std::set<juce::String> uuids;
    if (!hasDrumKit(graph))
        return uuids;
    for (auto* node : graph.getNodes())
        if (node != nullptr && dynamic_cast<TimelineMidiSourceModule*>(node->getProcessor()) != nullptr &&
            !drumKitsPlayedBy(graph, node->nodeID).empty())
            uuids.insert(node->properties["uuid"].toString());
    uuids.erase(juce::String()); // a node with no identity yet is no track's
    return uuids;
}

void linkDrumKitsToTracks(juce::AudioProcessorGraph& graph) {
    const bool anyKit = hasDrumKit(graph);
    for (auto* node : graph.getNodes()) {
        auto* trackIn = node != nullptr ? dynamic_cast<TimelineMidiSourceModule*>(node->getProcessor()) : nullptr;
        if (trackIn == nullptr)
            continue;
        std::vector<DrumClipControls::Ptr> controls;
        if (anyKit)
            for (auto* kit : drumKitsPlayedBy(graph, node->nodeID))
                controls.push_back(kit->clipControls());
        trackIn->linkDrumKits(controls);
    }
}

} // namespace synth
