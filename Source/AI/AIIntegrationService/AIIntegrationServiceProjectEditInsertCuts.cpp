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

// Feeds `to` from `uid`'s right leg, in place of its left leg fanned there. An input anything else feeds is left as the
// plan wired it. `right` < 0 (a module with no right leg) feeds an empty input from the left leg.
void feedRight(Graph& graph, juce::uint32 uid, int right, const Graph::NodeAndChannel& to) {
    const Graph::Connection fan{{Graph::NodeID(uid), 0}, to};
    for (const auto& c : graph.getConnections())
        if (c.destination == to && c != fan)
            return;
    if (right > 0)
        graph.removeConnection(fan, Graph::UpdateKind::none);
    graph.addConnection({{Graph::NodeID(uid), juce::jmax(0, right)}, to}, Graph::UpdateKind::none);
}

// `cut` was a source's left leg, now routed through `path`. A plan often names that leg alone, which leaves a stereo
// source's right leg on its old cable, dry beside the effects. It takes the same route here: old cable cut, right
// leg wired through every module of the path that has one.
void takeRightLegAlong(Graph& graph, const Graph::Connection& cut, const std::vector<juce::uint32>& path) {
    const auto from = cut.source.nodeID;
    int right = visibleRightLeg(graph, from.uid, /*isInput*/ false);
    if (right <= 0 || cut.source.channelIndex != 0 || !graph.isConnected({cut.source, {Graph::NodeID(path[0]), 0}}))
        return;
    std::vector<Graph::Connection> old;
    for (const auto& c : graph.getConnections()) {
        if (c.source.nodeID != from || c.source.channelIndex != right)
            continue;
        if (std::count(path.begin(), path.end(), c.destination.nodeID.uid) != 0)
            return; // the plan routed the right leg itself
        if (c.destination.nodeID == cut.destination.nodeID)
            old.push_back(c);
    }
    if (old.empty())
        return;
    for (const auto& c : old)
        graph.removeConnection(c, Graph::UpdateKind::none);
    auto previous = from.uid;
    for (const auto uid : path) {
        const int in = visibleRightLeg(graph, uid, /*isInput*/ true);
        if (in > 0)
            feedRight(graph, previous, right, {Graph::NodeID(uid), in});
        right = visibleRightLeg(graph, uid, /*isInput*/ false);
        previous = uid;
    }
    for (const auto& c : old)
        feedRight(graph, previous, right, c.destination);
}

juce::String joinWords(juce::StringArray words) {
    if (words.size() < 2)
        return words.joinIntoString("");
    const auto last = words[words.size() - 1];
    words.remove(words.size() - 1);
    return words.joinIntoString(", ") + " and " + last;
}

} // namespace

void cutCablesUnderInsertedEffects(juce::AudioProcessorGraph& graph,
                                   const std::vector<juce::AudioProcessorGraph::Connection>& before,
                                   const std::set<juce::uint32>& freshIds, const juce::String& request,
                                   std::vector<PlanNote>& notes) {
    if (freshIds.empty() || asksForParallel(request))
        return;
    std::vector<std::pair<Graph::Connection, std::vector<juce::uint32>>> cuts;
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
                cuts.emplace_back(cable, path);
                routes.emplace(std::make_pair(a, b), path);
                break;
            }
        }
    }
    if (cuts.empty())
        return;
    for (const auto& [cable, path] : cuts)
        graph.removeConnection(cable, Graph::UpdateKind::none);
    for (const auto& [cable, path] : cuts)
        takeRightLegAlong(graph, cable, path);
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
