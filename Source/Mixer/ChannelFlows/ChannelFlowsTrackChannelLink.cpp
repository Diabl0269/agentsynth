// ChannelFlowsTrackChannelLink.cpp
//
// The two signal-reach queries the track <-> channel link rule (docs/mixer/mixer.md#channels-follow-audio-not-tracks)
// is decided from: forward from a track's own source node to the Channel Strip it plays into, and backward from a
// Channel Strip to every track source that feeds it. Both are pure graph reads -- no mutation, no undo, no TimelineDoc
// -- so they live in Core next to the rest of ChannelFlows.
//
// findTrackSourcesFeedingStrip() is StemSession.cpp's former private upstreamTrackSources()
// (stem file naming) promoted verbatim to a shared Core query: "which track feeds this strip" is the
// same question the stem namer and the link rule both ask, so there is one BFS for both rather than
// two copies that could drift.

#include "ChannelFlows.h"

#include "ChannelFlowsInternal.h"
#include "Modules/MasterModule.h"
#include "Modules/ModuleBase.h"
#include "Modules/RecordTapModule.h"
#include <algorithm>

namespace synth {

namespace {

// True when `conn` carries signal (audio or MIDI) rather than a hidden modulation leg -- the same
// two exclusions ChannelFlows' own isSignalEdge rule uses (that function is private to the "Make
// channel" implementation, so this mirrors just the parts a plain reach walk needs rather than
// exposing it): never cross an AttenuverterModule on either end (AudioEngine::addModRouting always
// wraps a hidden mod leg in one of these), and never treat an audio edge landing on a PortRole::
// ModCV input as part of the signal path (a plain CV cable into some other track's cutoff must not
// make that track "feed" this strip) — nor on a PortRole::Sidechain key, by the same
// isSignalPathInputRole rule. Unlike ChannelFlows' full rule, this does not resolve through
// macro ports first (resolveThroughPorts) - a CV cable that enters a strip's macro through an
// auto-ported Mono jack is a rare enough patch shape that treating it as signal here is an
// acceptable simplification for a display/naming decision, not a routing one.
//
// Moved here from StemSession.cpp's isStemNamingSignalEdge - see the file comment - and
// expressed through ChannelFlowsInternal.h's shared node predicates rather than its own casts.
bool isLinkSignalEdge(juce::AudioProcessorGraph& graph, const juce::AudioProcessorGraph::Connection& conn) {
    auto* srcProcessor = processorFor(graph, conn.source.nodeID);
    auto* dstProcessor = processorFor(graph, conn.destination.nodeID);
    if (srcProcessor == nullptr || dstProcessor == nullptr)
        return false;
    if (isAttenuverter(srcProcessor) || isAttenuverter(dstProcessor))
        return false;
    if (conn.source.isMIDI())
        return true;
    if (auto* module = dynamic_cast<ModuleBase*>(dstProcessor))
        return isSignalPathInputRole(module->mapInputChannel(conn.destination.channelIndex).role);
    return true;
}

// The three nodes a forward walk must never expand PAST - the same terminals
// findUnchanneledOutputFeeds stops at. Reaching one ends that branch; it is never a strip, so it
// can only ever end the search, never answer it.
bool isReachTerminal(const juce::AudioProcessor* processor) {
    if (processor == nullptr)
        return true;
    if (dynamic_cast<const RecordTapModule*>(processor) != nullptr ||
        dynamic_cast<const MasterModule*>(processor) != nullptr)
        return true;
    return dynamic_cast<const juce::AudioProcessorGraph::AudioGraphIOProcessor*>(processor) != nullptr;
}

bool contains(const std::vector<juce::AudioProcessorGraph::NodeID>& ids, juce::AudioProcessorGraph::NodeID id) {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}

} // namespace

// A track whose signal fans out and reaches TWO distinct strips gets whichever the BFS visits
// first -- arbitrary but deterministic. docs/mixer/mixer.md#channels-follow-audio-not-tracks's link rule is defined
// channel-side ("is THIS track the channel's only source"), so a track feeding two channels at once is out of scope.
juce::AudioProcessorGraph::NodeID findStripFedByTrackSource(juce::AudioProcessorGraph& graph,
                                                            juce::AudioProcessorGraph::NodeID trackSourceId) {
    if (graph.getNodeForId(trackSourceId) == nullptr)
        return {};

    std::vector<juce::AudioProcessorGraph::NodeID> visited{trackSourceId};
    std::vector<juce::AudioProcessorGraph::NodeID> queue{trackSourceId};
    const auto connections = graph.getConnections();

    while (!queue.empty()) {
        const auto nodeId = queue.front();
        queue.erase(queue.begin());

        for (const auto& conn : connections) {
            if (conn.source.nodeID != nodeId || !isLinkSignalEdge(graph, conn))
                continue;
            const auto destId = conn.destination.nodeID;
            if (contains(visited, destId))
                continue;
            visited.push_back(destId);

            auto* destProcessor = processorFor(graph, destId);
            if (isStrip(destProcessor))
                return destId; // the first strip this track's signal reaches - see the header comment
            if (isReachTerminal(destProcessor))
                continue; // the signal left the patch here without ever passing a strip

            queue.push_back(destId);
        }
    }
    return {};
}

std::vector<juce::AudioProcessorGraph::NodeID> findTrackSourcesFeedingStrip(juce::AudioProcessorGraph& graph,
                                                                            juce::AudioProcessorGraph::NodeID stripId) {
    std::vector<juce::AudioProcessorGraph::NodeID> tracks;
    if (graph.getNodeForId(stripId) == nullptr)
        return tracks;

    std::vector<juce::AudioProcessorGraph::NodeID> visited{stripId};
    std::vector<juce::AudioProcessorGraph::NodeID> queue{stripId};
    const auto connections = graph.getConnections();

    while (!queue.empty()) {
        const auto nodeId = queue.front();
        queue.erase(queue.begin());

        for (const auto& conn : connections) {
            if (conn.destination.nodeID != nodeId || !isLinkSignalEdge(graph, conn))
                continue;
            const auto sourceId = conn.source.nodeID;
            if (contains(visited, sourceId))
                continue;
            visited.push_back(sourceId);

            auto* sourceProcessor = processorFor(graph, sourceId);
            if (isTrackSourceNode(sourceProcessor)) {
                if (!contains(tracks, sourceId))
                    tracks.push_back(sourceId);
                continue; // a track source has no inputs of its own - nothing to enqueue
            }
            if (isStrip(sourceProcessor))
                continue; // never expand past another strip - see the header comment

            queue.push_back(sourceId);
        }
    }
    return tracks;
}

std::vector<juce::AudioProcessorGraph::NodeID> findStripFeedNodes(juce::AudioProcessorGraph& graph,
                                                                  juce::AudioProcessorGraph::NodeID stripId) {
    std::vector<juce::AudioProcessorGraph::NodeID> feeders;
    if (graph.getNodeForId(stripId) == nullptr)
        return feeders;

    std::vector<juce::AudioProcessorGraph::NodeID> visited{stripId};
    std::vector<juce::AudioProcessorGraph::NodeID> queue{stripId};
    const auto connections = graph.getConnections();
    for (size_t head = 0; head < queue.size(); ++head) {
        for (const auto& conn : connections) {
            if (conn.destination.nodeID != queue[head] || !isLinkSignalEdge(graph, conn))
                continue;
            const auto sourceId = conn.source.nodeID;
            if (contains(visited, sourceId))
                continue;
            visited.push_back(sourceId);
            feeders.push_back(sourceId);
            // Another strip ends its own channel; a track source has no inputs of its own.
            if (!isStrip(processorFor(graph, sourceId)) && !isTrackSourceNode(processorFor(graph, sourceId)))
                queue.push_back(sourceId);
        }
    }
    return feeders;
}

// Fans out on purpose (a Track In feeds several instruments), so this is a plain reachability walk over
// edges rather than resolveThroughPorts' single-edge follow. Only port nodes are expanded: a real module
// that happens to forward MIDI is a destination in its own right, not a pass-through.
std::vector<MidiReachLeg> findMidiNodesReachedFrom(juce::AudioProcessorGraph& graph,
                                                   juce::AudioProcessorGraph::NodeID sourceId) {
    std::vector<MidiReachLeg> reached;
    if (graph.getNodeForId(sourceId) == nullptr)
        return reached;

    const auto connections = graph.getConnections();
    std::vector<juce::AudioProcessorGraph::NodeID> expanded{sourceId};
    std::vector<juce::AudioProcessorGraph::NodeID> queue{sourceId};
    while (!queue.empty()) {
        const auto nodeId = queue.back();
        queue.pop_back();
        for (const auto& conn : connections) {
            if (conn.source.nodeID != nodeId || conn.source.channelIndex != juce::AudioProcessorGraph::midiChannelIndex)
                continue;
            const auto destId = conn.destination.nodeID;
            if (destId == sourceId)
                continue;
            if (!isMacroPortNode(processorFor(graph, destId))) {
                reached.push_back({destId, conn});
                continue;
            }
            if (!contains(expanded, destId)) {
                expanded.push_back(destId);
                queue.push_back(destId);
            }
        }
    }
    return reached;
}

TrackChannelReachMap::TrackChannelReachMap(juce::AudioProcessorGraph& graph)
    : graph_(graph) {
    for (const auto& conn : graph.getConnections()) {
        if (!isLinkSignalEdge(graph, conn))
            continue;
        out_[conn.source.nodeID].push_back(conn.destination.nodeID);
        in_[conn.destination.nodeID].push_back(conn.source.nodeID);
    }
}

juce::AudioProcessorGraph::NodeID TrackChannelReachMap::stripFedByTrackSource(NodeID trackSourceId) const {
    if (const auto cached = stripBySource_.find(trackSourceId); cached != stripBySource_.end())
        return cached->second;

    NodeID found{};
    if (graph_.getNodeForId(trackSourceId) != nullptr) {
        std::vector<NodeID> visited{trackSourceId};
        std::vector<NodeID> queue{trackSourceId};
        for (size_t head = 0; head < queue.size() && found == NodeID{}; ++head) {
            const auto edges = out_.find(queue[head]);
            if (edges == out_.end())
                continue;
            for (const auto destId : edges->second) {
                if (contains(visited, destId))
                    continue;
                visited.push_back(destId);
                auto* destProcessor = processorFor(graph_, destId);
                if (isStrip(destProcessor)) {
                    found = destId;
                    break;
                }
                if (!isReachTerminal(destProcessor))
                    queue.push_back(destId);
            }
        }
    }
    stripBySource_[trackSourceId] = found;
    return found;
}

const std::vector<juce::AudioProcessorGraph::NodeID>&
TrackChannelReachMap::trackSourcesFeedingStrip(NodeID stripId) const {
    if (const auto cached = feedersByStrip_.find(stripId); cached != feedersByStrip_.end())
        return cached->second;

    std::vector<NodeID> tracks;
    if (graph_.getNodeForId(stripId) != nullptr) {
        std::vector<NodeID> visited{stripId};
        std::vector<NodeID> queue{stripId};
        for (size_t head = 0; head < queue.size(); ++head) {
            const auto edges = in_.find(queue[head]);
            if (edges == in_.end())
                continue;
            for (const auto sourceId : edges->second) {
                if (contains(visited, sourceId))
                    continue;
                visited.push_back(sourceId);
                auto* sourceProcessor = processorFor(graph_, sourceId);
                if (isTrackSourceNode(sourceProcessor)) {
                    if (!contains(tracks, sourceId))
                        tracks.push_back(sourceId);
                } else if (!isStrip(sourceProcessor)) {
                    queue.push_back(sourceId);
                }
            }
        }
    }
    return feedersByStrip_.emplace(stripId, std::move(tracks)).first->second;
}

} // namespace synth
