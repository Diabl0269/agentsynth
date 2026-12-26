// An effect a merge plan wires between two live modules sits IN the chain: the cable it sits on is cut. A merge has no
// way to cut a cable, so without this the old cable runs beside the new path (the dry signal doubled, the wet summed).
// Documented in docs/ai/timeline-ops.md#one-bad-detail-does-not-sink-the-plan.
#include "AI/AIStateMapper/GraphRebuildBatch.h"
#include "AIIntegrationServiceInternal.h"
#include "Modules/ModuleBase.h"

#include <algorithm>
#include <map>

namespace synth::projectedit {

namespace {

using Graph = juce::AudioProcessorGraph;

// Words that ask for the new effect beside the old signal instead of in it.
bool asksForParallel(const juce::String& request) {
    const auto words = userWordsOf(request).toLowerCase();
    for (const char* word : {"parallel", "send", "alongside", "blend", "side by side", "in addition"})
        if (words.contains(word))
            return true;
    return false;
}

// True when `from` reaches `target` by cables through `fresh` modules only. The channel is not followed through a fresh
// module (a mono source may feed a stereo effect whose two outputs go to both legs of the target).
bool reachesThroughFresh(const Graph& graph, juce::uint32 from, const Graph::NodeAndChannel& target,
                         const std::set<juce::uint32>& fresh, std::set<juce::uint32>& visited,
                         std::vector<juce::uint32>& path) {
    if (!visited.insert(from).second)
        return false;
    path.push_back(from);
    for (const auto& c : graph.getConnections()) {
        if (c.source.nodeID.uid != from)
            continue;
        const auto& to = c.destination;
        if (to.nodeID == target.nodeID && to.channelIndex == target.channelIndex)
            return true;
        if (fresh.count(to.nodeID.uid) != 0 && reachesThroughFresh(graph, to.nodeID.uid, target, fresh, visited, path))
            return true;
    }
    path.pop_back();
    return false;
}

juce::String typeOf(const Graph& graph, juce::uint32 uid) {
    auto* node = graph.getNodeForId(Graph::NodeID(uid));
    return node != nullptr ? AIStateMapper::getFactoryTypeName(node->getProcessor()) : juce::String();
}

// The raw right audio leg a visible jack of `uid` carries on that side, or -1 (mono, or joined on its left leg alone).
int visibleRightLeg(const Graph& graph, juce::uint32 uid, bool isInput) {
    auto* node = graph.getNodeForId(Graph::NodeID(uid));
    auto* module = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
    const int right = module != nullptr ? module->rightAudioLegChannel() : -1;
    if (right <= 0)
        return -1;
    const int jacks = isInput ? module->getVisibleInputPortCount() : module->getVisibleOutputPortCount();
    for (int jack = 0; jack < jacks; ++jack)
        for (const auto& t : module->getJackTargets(jack, isInput))
            for (int v = 0; v < t.voiceSpan; ++v) // a joined effect jack covers both legs with one span
                if (t.role == PortRole::Audio && t.rawHeadChannel + v * t.rawStride == right)
                    return right;
    return -1;
}

// Feeds `to` from `uid`'s right leg, in place of its left leg fanned there. An input that anything but `leaving` feeds
// stays as the plan wired it. `right` < 0 (a module with no right leg) feeds an empty input from the left leg.
void feedRight(Graph& graph, juce::uint32 uid, int right, const Graph::NodeAndChannel& to,
               const Graph::Connection& leaving) {
    const Graph::Connection fan{{Graph::NodeID(uid), 0}, to};
    for (const auto& c : graph.getConnections())
        if (c.destination == to && c != fan && c != leaving)
            return;
    if (right > 0)
        graph.removeConnection(fan, Graph::UpdateKind::none);
    graph.addConnection({{Graph::NodeID(uid), juce::jmax(0, right)}, to}, Graph::UpdateKind::none);
}

juce::String joinWords(juce::StringArray words) {
    if (words.size() < 2)
        return words.joinIntoString("");
    const auto last = words[words.size() - 1];
    words.remove(words.size() - 1);
    return words.joinIntoString(", ") + " and " + last;
}

} // namespace

std::set<juce::uint32> addedSince(const juce::AudioProcessorGraph& graph,
                                  const std::set<juce::AudioProcessorGraph::NodeID>& before) {
    std::set<juce::uint32> added;
    for (auto* node : graph.getNodes())
        if (before.count(node->nodeID) == 0)
            added.insert(node->nodeID.uid);
    return added;
}

void routeRightLegsWithTheLeft(juce::AudioProcessorGraph& graph,
                               const std::vector<juce::AudioProcessorGraph::Connection>& before,
                               const std::set<juce::uint32>& freshIds, const juce::String& request) {
    if (freshIds.empty() || asksForParallel(request))
        return;
    for (const auto& old : before) {
        const auto from = old.source.nodeID;
        if (old.source.channelIndex <= 0 || freshIds.count(old.destination.nodeID.uid) != 0 ||
            old.source.channelIndex != visibleRightLeg(graph, from.uid, /*isInput*/ false) || !graph.isConnected(old) ||
            !graph.isConnected({{from, 0}, {old.destination.nodeID, 0}}))
            continue;
        std::vector<juce::uint32> path;
        bool planRoutedRight = false;
        for (const auto& c : graph.getConnections()) {
            if (c.source.nodeID != from || freshIds.count(c.destination.nodeID.uid) == 0)
                continue;
            planRoutedRight = planRoutedRight || c.source == old.source;
            std::set<juce::uint32> visited;
            if (path.empty() && c.source.channelIndex == 0 && c.destination.channelIndex == 0)
                reachesThroughFresh(graph, c.destination.nodeID.uid, {old.destination.nodeID, 0}, freshIds, visited,
                                    path); // fills `path` when it does
        }
        if (path.empty() || planRoutedRight)
            continue;
        int right = old.source.channelIndex;
        auto previous = from.uid;
        for (const auto uid : path) {
            if (const int in = visibleRightLeg(graph, uid, /*isInput*/ true); in > 0)
                feedRight(graph, previous, right, {Graph::NodeID(uid), in}, old);
            right = visibleRightLeg(graph, uid, /*isInput*/ false);
            previous = uid;
        }
        feedRight(graph, previous, right, old.destination, old);
    }
}

void cutCablesUnderInsertedEffects(juce::AudioProcessorGraph& graph,
                                   const std::vector<juce::AudioProcessorGraph::Connection>& before,
                                   const std::set<juce::uint32>& freshIds, const juce::String& request,
                                   std::vector<PlanNote>& notes) {
    if (freshIds.empty() || asksForParallel(request))
        return;
    std::vector<Graph::Connection> cuts;
    std::map<std::pair<juce::uint32, juce::uint32>, std::vector<juce::uint32>> routes;
    for (const auto& cable : before) {
        const auto a = cable.source.nodeID.uid, b = cable.destination.nodeID.uid;
        if (freshIds.count(a) != 0 || freshIds.count(b) != 0 || !graph.isConnected(cable))
            continue;
        for (const auto& c : graph.getConnections()) {
            if (c.source != cable.source || freshIds.count(c.destination.nodeID.uid) == 0)
                continue;
            std::set<juce::uint32> visited;
            std::vector<juce::uint32> path;
            if (reachesThroughFresh(graph, c.destination.nodeID.uid, cable.destination, freshIds, visited, path)) {
                cuts.push_back(cable);
                routes.emplace(std::make_pair(a, b), path);
                break;
            }
        }
    }
    if (cuts.empty())
        return;
    // A right leg the new modules have no room for (a mono effect) still leaves its old cable once they feed that
    // input.
    for (const auto& cable : before) {
        const auto route = routes.find({cable.source.nodeID.uid, cable.destination.nodeID.uid});
        if (route == routes.end() || cable.source.channelIndex <= 0 ||
            cable.source.channelIndex != visibleRightLeg(graph, cable.source.nodeID.uid, /*isInput*/ false))
            continue;
        for (const auto& c : graph.getConnections())
            if (c.destination == cable.destination && c.source.nodeID.uid == route->second.back()) {
                cuts.push_back(cable);
                break;
            }
    }
    for (const auto& cable : cuts)
        graph.removeConnection(cable, Graph::UpdateKind::none);
    GraphRebuildBatch::rebuild(graph);
    for (const auto& [ends, path] : routes) {
        juce::StringArray effects;
        for (const auto uid : path)
            effects.addIfNotAlreadyThere(typeOf(graph, uid));
        notes.push_back({PlanNote::Kind::Repaired,
                         {},
                         "put the " + joinWords(effects) + " in the chain between the " + typeOf(graph, ends.first) +
                             " and the " + typeOf(graph, ends.second)});
    }
}

} // namespace synth::projectedit
