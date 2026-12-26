// Concern: finding a bus's chain head and moving a bus's feeds onto it. See MixerBusHead.h.

#include "MixerBusHead.h"

#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "MixerSends.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/MacroInletModule.h"
#include "Modules/MacroOutletModule.h"
#include "Modules/ModuleBase.h"
#include <algorithm>
#include <functional>
#include <vector>

namespace synth {

namespace {
using NodeID = juce::AudioProcessorGraph::NodeID;
using Connection = juce::AudioProcessorGraph::Connection;

bool isStrip(juce::AudioProcessorGraph& graph, NodeID id) {
    auto* node = graph.getNodeForId(id);
    return node != nullptr && dynamic_cast<ChannelStripModule*>(node->getProcessor()) != nullptr;
}

// A module's right audio leg, 0 when it has none (a mono-style module takes both legs on ch0).
int rightLegOf(juce::AudioProcessorGraph& graph, NodeID id) {
    auto* node = graph.getNodeForId(id);
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    const int right = module != nullptr ? module->rightAudioLegChannel() : -1;
    return right >= 0 ? right : 0;
}

using IntoFn = std::function<std::vector<Connection>(NodeID)>;

bool isMacroPort(juce::AudioProcessorGraph& graph, NodeID id) {
    auto* node = graph.getNodeForId(id);
    auto* processor = node != nullptr ? node->getProcessor() : nullptr;
    return dynamic_cast<MacroInletModule*>(processor) != nullptr ||
           dynamic_cast<MacroOutletModule*>(processor) != nullptr;
}

// A strip, or a macro port with a feed behind it (a send crossing a macro boundary runs strip -> outlet -> inlet).
bool isFeed(juce::AudioProcessorGraph& graph, NodeID id, const IntoFn& into, int depth) {
    if (isStrip(graph, id))
        return true;
    if (depth > 16 || !isMacroPort(graph, id))
        return false;
    for (const auto& c : into(id))
        if (isFeed(graph, c.source.nodeID, into, depth + 1))
            return true;
    return false;
}

IntoFn intoOf(const std::vector<Connection>& cables) {
    return [&cables](NodeID node) {
        std::vector<Connection> in;
        for (const auto& c : cables)
            if (c.destination.nodeID == node)
                in.push_back(c);
        return in;
    };
}

// The distinct nodes with a signal edge into `node` that are inserts: not a strip, and not a port a strip feeds.
std::vector<NodeID> chainPredecessors(juce::AudioProcessorGraph& graph, const std::vector<Connection>& cables,
                                      NodeID node) {
    const auto into = intoOf(cables);
    std::vector<NodeID> preds;
    for (const auto& c : cables) {
        if (c.destination.nodeID != node || !isSignalEdge(graph, cables, c) || isFeed(graph, c.source.nodeID, into, 0))
            continue;
        if (std::find(preds.begin(), preds.end(), c.source.nodeID) == preds.end())
            preds.push_back(c.source.nodeID);
    }
    return preds;
}

// The signal cables from feeds (strips, or ports behind them) landing on the strip's left or right input.
std::vector<Connection> feedsIntoStrip(juce::AudioProcessorGraph& graph, NodeID busStrip) {
    const auto cables = graph.getConnections();
    const auto into = intoOf(cables);
    std::vector<Connection> feeds;
    for (const auto& c : cables)
        if (c.destination.nodeID == busStrip && isFeed(graph, c.source.nodeID, into, 0) &&
            (c.destination.channelIndex == 0 || c.destination.channelIndex == ChannelStripModule::kRightBase) &&
            isSignalEdge(graph, cables, c))
            feeds.push_back(c);
    return feeds;
}

// Re-lands every feed on `node`'s left / right inputs; the old cables go only once the new ones exist.
void moveFeedsOnto(juce::AudioProcessorGraph& graph, const std::vector<Connection>& feeds, NodeID node, int left,
                   int right) {
    for (const auto& c : feeds) {
        const int channel = c.destination.channelIndex == 0 ? left : right;
        graph.addConnection({c.source, {node, channel}});
        graph.removeConnection(c);
    }
}
} // namespace

bool isBusFeedSource(juce::AudioProcessorGraph& graph, NodeID source, const IntoFn& into) {
    return isFeed(graph, source, into, 0);
}

bool isBusFeedSource(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables, NodeID source) {
    return isFeed(graph, source, [&cables](NodeID node) { return cables.into(node); }, 0);
}

// Walks backward from the strip like the insert list's own bus walk, so the two always agree on the chain.
NodeID busChainHead(juce::AudioProcessorGraph& graph, NodeID busStrip) {
    const auto cables = graph.getConnections();
    std::vector<NodeID> visited{busStrip};
    NodeID current = busStrip;
    for (int steps = 0; steps < 64; ++steps) {
        const auto preds = chainPredecessors(graph, cables, current);
        if (preds.empty())
            return current;
        if (preds.size() > 1)
            return busStrip; // a branching chain has no single head: keep feeding the strip
        if (std::find(visited.begin(), visited.end(), preds.front()) != visited.end())
            return current;
        visited.push_back(preds.front());
        current = preds.front();
    }
    return current;
}

std::pair<int, int> busHeadInputChannels(juce::AudioProcessorGraph& graph, NodeID head, NodeID busStrip) {
    if (head == busStrip)
        return {0, ChannelStripModule::kRightBase};
    return {0, rightLegOf(graph, head)};
}

bool routeBusFeedsThroughChain(juce::AudioProcessorGraph& graph, NodeID busStrip) {
    const auto head = busChainHead(graph, busStrip);
    if (head == busStrip)
        return false;
    const auto cables = graph.getConnections();
    for (const auto& c : cables)
        if (c.destination.nodeID == head && isSignalEdge(graph, cables, c))
            return false; // already fed: sends (or a source) land on the head
    const auto feeds = feedsIntoStrip(graph, busStrip);
    if (feeds.empty())
        return false;
    const auto [left, right] = busHeadInputChannels(graph, head, busStrip);
    moveFeedsOnto(graph, feeds, head, left, right);
    return true;
}

int routeAllBusFeedsThroughChains(juce::AudioProcessorGraph& graph) {
    std::vector<NodeID> buses;
    for (auto* node : graph.getNodes())
        if (node != nullptr && isBusStrip(graph, node->nodeID))
            buses.push_back(node->nodeID);
    int moved = 0;
    for (const auto bus : buses)
        moved += routeBusFeedsThroughChain(graph, bus) ? 1 : 0;
    return moved;
}

bool spliceInBusHead(juce::AudioProcessorGraph& graph, NodeID busStrip, NodeID node) {
    if (graph.getNodeForId(node) == nullptr || node == busStrip)
        return false;
    const int right = rightLegOf(graph, node);
    const Connection left{{node, 0}, {busStrip, 0}};
    const Connection rightEdge{{node, right}, {busStrip, ChannelStripModule::kRightBase}};
    if (!graph.addConnection(left))
        return false;
    if (!graph.addConnection(rightEdge)) {
        graph.removeConnection(left);
        return false;
    }
    // The new cables come from a non-strip, so they are not among the feeds being moved.
    moveFeedsOnto(graph, feedsIntoStrip(graph, busStrip), node, 0, right);
    return true;
}

} // namespace synth
