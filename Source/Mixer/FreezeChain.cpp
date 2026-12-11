// Concern: which graph nodes a frozen track switches off, and whether it may freeze at all. See
// docs/timeline/freeze.md.
#include "FreezeChain.h"

#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/TrackChannelLink.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/ModuleBase.h"
#include <algorithm>

namespace synth {

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

bool contains(const std::vector<NodeID>& ids, NodeID id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); }

// A module outside the chain whose every output ends in the chain (an envelope or modulation helper between the
// track and its instrument) goes quiet with the chain, so it does not count as a second listener.
bool onlyFeedsChain(juce::AudioProcessorGraph& graph, const std::vector<NodeID>& chain, NodeID stripId, NodeID id,
                    std::vector<NodeID>& seen) {
    if (contains(seen, id))
        return true;
    seen.push_back(id);
    for (const auto& c : graph.getConnections()) {
        if (c.source.nodeID != id || contains(chain, c.destination.nodeID) || c.destination.nodeID == stripId)
            continue;
        if (!onlyFeedsChain(graph, chain, stripId, c.destination.nodeID, seen))
            return false;
    }
    return true;
}

bool onlyFeedsChain(juce::AudioProcessorGraph& graph, const std::vector<NodeID>& chain, NodeID stripId, NodeID id) {
    std::vector<NodeID> seen;
    return onlyFeedsChain(graph, chain, stripId, id, seen);
}

FreezeChain refuse(FreezeChain chain, const juce::String& why) {
    chain.nodes.clear();
    chain.problem = why;
    return chain;
}

} // namespace

FreezeChain resolveFreezeChain(juce::AudioProcessorGraph& graph, const TimelineDoc& doc, TrackId track) {
    FreezeChain chain;
    const auto* t = doc.getTrack(track);
    if (t == nullptr || (t->kind != TrackKind::Midi && t->kind != TrackKind::Audio))
        return refuse(chain, "Only a MIDI or audio track can be frozen");

    const auto link = resolveTrackChannelLink(graph, doc, track);
    if (!link.hasChannel)
        return refuse(chain, "Nothing to freeze: the track has no mixer channel");
    if (!link.linked)
        return refuse(chain, "Can't freeze: its mixer channel is shared with another track");
    chain.strip = link.stripId;
    chain.stripUuid = link.stripUuid;

    auto* stripNode = graph.getNodeForId(link.stripId);
    auto* strip = stripNode != nullptr ? dynamic_cast<ChannelStripModule*>(stripNode->getProcessor()) : nullptr;
    if (strip == nullptr || strip->isBus())
        return refuse(chain, "Can't freeze a bus");

    const auto feeders = findStripFeedNodes(graph, link.stripId);
    for (const auto id : feeders) {
        auto* node = graph.getNodeForId(id);
        if (node != nullptr && dynamic_cast<ChannelStripModule*>(node->getProcessor()) != nullptr)
            return refuse(chain, "Can't freeze: its chain runs through another channel");
    }

    for (const auto& conn : graph.getConnections()) {
        const bool fromChain = contains(feeders, conn.source.nodeID);
        const bool toChain = contains(feeders, conn.destination.nodeID);
        // Something in the chain also feeds (or modulates) a module outside it, so switching it off would change
        // what that module hears.
        if (fromChain && !toChain && conn.destination.nodeID != link.stripId &&
            !onlyFeedsChain(graph, feeders, link.stripId, conn.destination.nodeID))
            return refuse(chain, "Can't freeze: part of its chain also feeds another module");
        // A key from outside is not in the render's future: the copy would not follow it.
        if (toChain && !fromChain && conn.destination.nodeID != link.stripId) {
            auto* node = graph.getNodeForId(conn.destination.nodeID);
            if (auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr)
                if (!conn.destination.isMIDI() &&
                    module->mapInputChannel(conn.destination.channelIndex).role == PortRole::Sidechain)
                    return refuse(chain, "Can't freeze: its chain listens to a sidechain key from another track");
        }
    }

    chain.nodes = feeders;
    return chain;
}

} // namespace synth
