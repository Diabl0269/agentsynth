#include "Timeline/TrackOwnership.h"
#include <algorithm>
#include <set>

namespace synth {

namespace {

using Adjacency = std::map<juce::String, std::vector<juce::String>>;
using Reach = std::map<juce::String, std::set<int>>;

constexpr int kNoOwner = -1;

// Index of the single track in `owners`, or kNoOwner when `owners` is empty or names two tracks.
int soleOwner(const std::set<int>& owners) { return owners.size() == 1 ? *owners.begin() : kNoOwner; }

// The graph as every rule below reads it: signal flow, modulation, and which nodes are pure modulators.
struct FlowView {
    Adjacency flowOut, flowNeighbours, modOut;
    std::set<juce::String> modulators;
};

FlowView buildFlowView(const OwnershipGraph& graph) {
    FlowView view;
    std::set<juce::String> hasFlowOut, hasModIn;
    for (const auto& [from, to] : graph.flowEdges) {
        // A cable touching a control node is modulation: out of it a mod edge, into it (a retrigger) nothing.
        if (graph.controlNodes.count(from) != 0) {
            view.modOut[from].push_back(to);
            continue;
        }
        if (graph.controlNodes.count(to) != 0)
            continue;
        view.flowOut[from].push_back(to);
        hasFlowOut.insert(from);
    }
    for (const auto& edge : graph.keyEdges)
        hasFlowOut.insert(edge.first);
    for (const auto& [from, to] : graph.modEdges) {
        view.modOut[from].push_back(to);
        hasModIn.insert(to);
    }

    // Same test as assignRows: modulation consumers, no modulation input, no signal leaving.
    view.modulators = graph.controlNodes;
    for (const auto& [id, consumers] : view.modOut)
        if (!consumers.empty() && hasFlowOut.count(id) == 0 && hasModIn.count(id) == 0)
            view.modulators.insert(id);

    // Flow neighbours with the modulators cut out of the picture, so a MIDI cable into one never claims it.
    for (const auto& [from, to] : graph.flowEdges) {
        if (view.modulators.count(from) != 0 || view.modulators.count(to) != 0)
            continue;
        view.flowNeighbours[from].push_back(to);
        view.flowNeighbours[to].push_back(from);
    }
    // One way: a feeder may join what it keys, never the other way round.
    for (const auto& [from, to] : graph.keyEdges)
        if (view.modulators.count(from) == 0 && view.modulators.count(to) == 0)
            view.flowNeighbours[from].push_back(to);
    return view;
}

// Marks `index` on every node reachable forward from `start`, never entering a modulator or a node `blocked` names.
template <class Blocked>
void forwardReach(const FlowView& view, const juce::String& start, int index, Reach& reachedBy, Blocked blocked) {
    std::vector<juce::String> stack{start};
    reachedBy[start].insert(index);
    while (!stack.empty()) {
        const auto node = stack.back();
        stack.pop_back();
        const auto next = view.flowOut.find(node);
        if (next == view.flowOut.end())
            continue;
        for (const auto& to : next->second)
            if (view.modulators.count(to) == 0 && !blocked(to) && reachedBy[to].insert(index).second)
                stack.push_back(to);
    }
}

Reach trackReach(const FlowView& view, const std::vector<std::pair<TrackId, juce::String>>& trackStarts) {
    Reach reachedBy;
    for (size_t t = 0; t < trackStarts.size(); ++t)
        forwardReach(view, trackStarts[t].second, static_cast<int>(t), reachedBy,
                     [](const juce::String&) { return false; });
    return reachedBy;
}

// The track of the nearest track-owned group around `node`, or an invalid id.
TrackId groupTrackOf(const OwnershipGraph& graph, const juce::String& node) {
    const OwnershipGraph::Group* group = nullptr;
    for (const auto& g : graph.groups)
        if (std::find(g.members.begin(), g.members.end(), node) != g.members.end()) {
            group = &g;
            break;
        }
    // Bounded by the group count, so a parent cycle in a damaged file cannot loop.
    for (size_t depth = 0; group != nullptr && depth < graph.groups.size(); ++depth) {
        if (group->track.isValid())
            return group->track;
        const auto& parent = group->parentId;
        const auto found = std::find_if(graph.groups.begin(), graph.groups.end(),
                                        [&parent](const OwnershipGraph::Group& g) { return g.id == parent; });
        group = parent.isNotEmpty() && found != graph.groups.end() ? &*found : nullptr;
    }
    return {};
}

LaneHome trackHome(TrackId track) { return {LaneHome::Kind::Track, track, {}}; }
LaneHome voiceHome(const juce::String& start) { return {LaneHome::Kind::Voice, {}, start}; }
LaneHome sharedHome() { return {LaneHome::Kind::Shared, {}, {}}; }

// Everything resolveLaneHomes has decided so far, one rule per method.
class HomeResolver {
public:
    HomeResolver(const OwnershipGraph& graph, const std::vector<std::pair<TrackId, juce::String>>& trackStarts)
        : graph_(graph)
        , starts_(trackStarts)
        , view_(buildFlowView(graph))
        , reach_(trackReach(view_, trackStarts)) {}

    std::map<juce::String, NodeHome> resolve() {
        claimByGroupAndCable();
        claimByVoice();
        claimByNeighbours();
        claimModulators();
        return std::move(homes_);
    }

private:
    bool homed(const juce::String& node) const { return homes_.count(node) != 0; }

    NodeHome& claim(const juce::String& node, const LaneHome& home) {
        auto& entry = homes_[node];
        entry.home = home;
        if (const auto reached = reach_.find(node); reached != reach_.end())
            entry.trackStartIndices.insert(reached->second.begin(), reached->second.end());
        return entry;
    }

    // What note sources no track reaches play on their own. A source whose cable runs straight into a track's chain has
    // no voice of its own and stays that chain's feeder.
    std::set<juce::String> ownVoiceNodes() const {
        std::set<juce::String> out;
        for (const auto& node : graph_.nodes) {
            if (graph_.noteSources.count(node) == 0 || reach_.count(node) != 0)
                continue;
            Reach reached;
            forwardReach(view_, node, 0, reached, [this](const juce::String& next) { return reach_.count(next) != 0; });
            if (reached.size() > 1)
                for (const auto& entry : reached)
                    out.insert(entry.first);
        }
        return out;
    }

    // The cable owners, ignoring what a voice plays on its own: a voice is not a feeder of the track whose effect it
    // happens to run into. Its cables are cut too, so nothing is adopted through it.
    std::map<juce::String, TrackId> cableOwnersOutside(const std::set<juce::String>& voiceNodes) const {
        auto trimmed = graph_;
        for (auto* edges : {&trimmed.flowEdges, &trimmed.keyEdges})
            std::erase_if(*edges, [&voiceNodes](const auto& edge) {
                return voiceNodes.count(edge.first) != 0 || voiceNodes.count(edge.second) != 0;
            });
        auto owners = resolveTrackOwners(trimmed, starts_);
        for (const auto& node : voiceNodes)
            owners.erase(node);
        return owners;
    }

    // Groups first; then the single cable owner; sinks are never a track's by cable.
    void claimByGroupAndCable() {
        const auto owners = cableOwnersOutside(ownVoiceNodes());
        for (const auto& node : graph_.nodes) {
            const bool hidden = graph_.hiddenNodes.count(node) != 0;
            if (const auto track = groupTrackOf(graph_, node); track.isValid() && !hidden) {
                claim(node, trackHome(track));
            } else if (view_.modulators.count(node) != 0) {
                continue;
            } else if (graph_.sinkNodes.count(node) != 0) {
                claim(node, {LaneHome::Kind::Bus, {}, node});
            } else if (const auto owner = owners.find(node); owner != owners.end()) {
                claim(node, trackHome(owner->second));
            } else if (const auto reached = reach_.find(node); reached != reach_.end() && reached->second.size() > 1) {
                claim(node, sharedHome());
            }
        }
    }

    // The forward-reach rule again, from each note source no track owns, over the nodes no track owns.
    void claimByVoice() {
        std::vector<juce::String> voiceStarts;
        for (const auto& node : graph_.nodes)
            if (graph_.noteSources.count(node) != 0 && !homed(node) && view_.modulators.count(node) == 0)
                voiceStarts.push_back(node);

        Reach reachedByVoice;
        for (size_t v = 0; v < voiceStarts.size(); ++v)
            forwardReach(view_, voiceStarts[v], static_cast<int>(v), reachedByVoice,
                         [this](const juce::String& node) { return homed(node); });

        for (const auto& [node, voices] : reachedByVoice) {
            auto& entry = claim(node, voices.size() == 1 ? voiceHome(voiceStarts[static_cast<size_t>(*voices.begin())])
                                                         : sharedHome());
            for (const int v : voices)
                entry.voices.insert(voiceStarts[static_cast<size_t>(v)]);
        }
    }

    // What the homed flow neighbours of `node` say, sinks left out.
    NodeHome neighbourUse(const juce::String& node) const {
        NodeHome use;
        const auto neighbours = view_.flowNeighbours.find(node);
        if (neighbours == view_.flowNeighbours.end())
            return use;
        for (const auto& other : neighbours->second) {
            if (graph_.sinkNodes.count(other) != 0)
                continue;
            if (const auto found = homes_.find(other); found != homes_.end()) {
                use.trackStartIndices.insert(found->second.trackStartIndices.begin(),
                                             found->second.trackStartIndices.end());
                use.voices.insert(found->second.voices.begin(), found->second.voices.end());
            }
        }
        return use;
    }

    bool isUnhomedSignal(const juce::String& node) const {
        return !homed(node) && view_.modulators.count(node) == 0 && reach_.count(node) == 0;
    }

    // Feeders join the one voice they touch; what is left is grouped by its cables.
    void claimByNeighbours() {
        for (bool changed = true; changed;) {
            changed = false;
            for (const auto& node : graph_.nodes) {
                if (!isUnhomedSignal(node))
                    continue;
                const auto use = neighbourUse(node);
                if (use.trackStartIndices.empty() && use.voices.size() == 1) {
                    claim(node, voiceHome(*use.voices.begin())).voices = use.voices;
                    changed = true;
                }
            }
        }
        for (const auto& node : graph_.nodes)
            if (!homed(node) && view_.modulators.count(node) == 0)
                claimIsland(node);
    }

    // The cable-connected unhomed nodes around `first`: Shared when two tracks or voices touch them, else a voice.
    void claimIsland(const juce::String& first) {
        std::vector<juce::String> island{first};
        std::set<juce::String> seen{first};
        NodeHome use;
        for (size_t i = 0; i < island.size(); ++i) {
            const auto touched = neighbourUse(island[i]);
            use.trackStartIndices.insert(touched.trackStartIndices.begin(), touched.trackStartIndices.end());
            use.voices.insert(touched.voices.begin(), touched.voices.end());
            const auto neighbours = view_.flowNeighbours.find(island[i]);
            if (neighbours == view_.flowNeighbours.end())
                continue;
            for (const auto& other : neighbours->second)
                if (!homed(other) && seen.insert(other).second)
                    island.push_back(other);
        }
        const bool shared = use.trackStartIndices.size() + use.voices.size() > 1;
        for (const auto& node : island) {
            auto& entry = claim(node, shared ? sharedHome() : voiceHome(first));
            entry.trackStartIndices.insert(use.trackStartIndices.begin(), use.trackStartIndices.end());
            if (shared)
                entry.voices.insert(use.voices.begin(), use.voices.end());
            else
                entry.voices.insert(first);
        }
    }

    // The one home of a modulator's homed consumers (a sink counts only when nothing else does), else Shared.
    bool followConsumers(const juce::String& node) {
        const auto consumers = view_.modOut.find(node);
        if (consumers == view_.modOut.end())
            return false;
        std::vector<const NodeHome*> used, sinks;
        for (const auto& consumer : consumers->second)
            if (const auto found = homes_.find(consumer); found != homes_.end())
                (found->second.home.kind == LaneHome::Kind::Bus ? sinks : used).push_back(&found->second);
        if (used.empty())
            used = sinks;
        if (used.empty())
            return false;

        LaneHome home = used.front()->home;
        std::set<int> tracks;
        std::set<juce::String> voices;
        for (const auto* use : used) {
            if (use->home != home)
                home = sharedHome();
            tracks.insert(use->trackStartIndices.begin(), use->trackStartIndices.end());
            voices.insert(use->voices.begin(), use->voices.end());
        }
        auto& entry = claim(node, home);
        entry.trackStartIndices.insert(tracks.begin(), tracks.end());
        entry.voices.insert(voices.begin(), voices.end());
        return true;
    }

    bool waitsOnAModulator(const juce::String& node) const {
        const auto consumers = view_.modOut.find(node);
        return consumers != view_.modOut.end() &&
               std::any_of(consumers->second.begin(), consumers->second.end(), [this](const juce::String& consumer) {
                   return view_.modulators.count(consumer) != 0 && !homed(consumer);
               });
    }

    // A group member keeps its group's track; the rest take their consumers' home, consumer end of a chain first.
    void claimModulators() {
        for (const auto& node : graph_.nodes)
            if (homed(node) && view_.modulators.count(node) != 0)
                addConsumerUse(node);
        for (const bool waitForChains : {true, false})
            for (bool changed = true; changed;) {
                changed = false;
                for (const auto& node : graph_.nodes)
                    if (!homed(node) && !(waitForChains && waitsOnAModulator(node)))
                        changed = followConsumers(node) || changed;
            }
        for (const auto& node : graph_.nodes)
            if (!homed(node))
                claim(node, voiceHome(node)).voices.insert(node);
    }

    void addConsumerUse(const juce::String& node) {
        const auto consumers = view_.modOut.find(node);
        if (consumers == view_.modOut.end())
            return;
        for (const auto& consumer : consumers->second)
            if (const auto found = reach_.find(consumer); found != reach_.end())
                homes_[node].trackStartIndices.insert(found->second.begin(), found->second.end());
    }

    const OwnershipGraph& graph_;
    const std::vector<std::pair<TrackId, juce::String>>& starts_;
    const FlowView view_;
    const Reach reach_;
    std::map<juce::String, NodeHome> homes_;
};

} // namespace

std::map<juce::String, TrackId> resolveTrackOwners(const OwnershipGraph& graph,
                                                   const std::vector<std::pair<TrackId, juce::String>>& trackStarts) {
    FlowView view = buildFlowView(graph);
    const auto& modulators = view.modulators;

    // 1. Reach per track, then exclusive ownership.
    const Reach reachedBy = trackReach(view, trackStarts);
    std::map<juce::String, int> owner;
    for (const auto& [node, tracks] : reachedBy)
        if (soleOwner(tracks) != kNoOwner)
            owner[node] = soleOwner(tracks);

    // 2. Feeders: unreached nodes adopt the one owner their owned flow neighbours agree on.
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& node : graph.nodes) {
            if (owner.count(node) != 0 || reachedBy.count(node) != 0 || modulators.count(node) != 0)
                continue;
            const auto neighbours = view.flowNeighbours.find(node);
            if (neighbours == view.flowNeighbours.end())
                continue;
            std::set<int> owners;
            for (const auto& other : neighbours->second) {
                if (graph.sinkNodes.count(other) != 0)
                    continue; // a shared sink says nothing about whose voice this is
                const auto found = owner.find(other);
                if (found != owner.end())
                    owners.insert(found->second);
            }
            if (soleOwner(owners) != kNoOwner) {
                owner[node] = soleOwner(owners);
                changed = true;
            }
        }
    }

    // 3. Modulators follow what they modulate. Unowned consumers are ignored, as arrange ignores row-less ones.
    // Repeats to a fixed point so a chain (LFO -> Attenuverter -> filter) resolves from its consumer end.
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& node : modulators) {
            if (owner.count(node) != 0)
                continue;
            std::set<int> owners;
            for (const auto& consumer : view.modOut[node]) {
                const auto found = owner.find(consumer);
                if (found != owner.end())
                    owners.insert(found->second);
            }
            if (soleOwner(owners) != kNoOwner) {
                owner[node] = soleOwner(owners);
                changed = true;
            }
        }
    }

    std::map<juce::String, TrackId> result;
    for (const auto& [node, track] : owner)
        result[node] = trackStarts[static_cast<size_t>(track)].first;
    return result;
}

std::map<juce::String, NodeHome> resolveLaneHomes(const OwnershipGraph& graph,
                                                  const std::vector<std::pair<TrackId, juce::String>>& trackStarts) {
    return HomeResolver(graph, trackStarts).resolve();
}

} // namespace synth
