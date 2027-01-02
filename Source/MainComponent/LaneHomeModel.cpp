// LaneHomeModel.cpp -- which track an automation lane belongs on. The rule is pure (synth::resolveLaneHomes,
// docs/timeline/automation.md#which-track-a-lane-lands-on); this unit feeds it from the live graph, macros and doc.
#include "LaneHomeModel.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "MacroSet.h"
#include "MainComponentInternal.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/TrackChannelLink.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/MacroInletModule.h"
#include "Modules/MacroOutletModule.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include <algorithm>

namespace synth {

namespace {

// The nodes of the graph and what each one is to the rule.
void addNodes(juce::AudioProcessorGraph& graph, OwnershipGraph& input, std::map<juce::uint32, juce::String>& keyOf) {
    for (auto* node : graph.getNodes()) {
        if (node == nullptr)
            continue;
        const auto key = ::detail::ownershipKey(*node);
        keyOf[node->nodeID.uid] = key;
        input.nodes.push_back(key);
        // The master, the Audio Output and a bus strip are where every voice ends: they never claim a voice.
        if (auto* io = dynamic_cast<juce::AudioProcessorGraph::AudioGraphIOProcessor*>(node->getProcessor());
            io != nullptr && io->getType() == juce::AudioProcessorGraph::AudioGraphIOProcessor::audioOutputNode)
            input.sinkNodes.insert(key);
        auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
        if (module == nullptr)
            continue;
        const auto type = module->getModuleType();
        auto* strip = dynamic_cast<ChannelStripModule*>(module);
        if (type == ModuleType::Master || (strip != nullptr && strip->isBus()))
            input.sinkNodes.insert(key);
        // LFO and Attenuverter cables carry modulation, not the track's signal.
        if (type == ModuleType::LFO || type == ModuleType::Attenuverter)
            input.controlNodes.insert(key);
        if (type == ModuleType::Attenuverter)
            input.hiddenNodes.insert(key);
        if (const auto* snapshots = module->getSnapshots(); snapshots != nullptr && snapshots->macro() != nullptr) {
            input.controlNodes.insert(key);
            input.hiddenNodes.insert(key);
        }
        if (type == ModuleType::Sequencer || type == ModuleType::PolySequencer || type == ModuleType::DrumSequencer)
            input.noteSources.insert(key);
    }
}

// A macro's snapshots modulate the modules they reach, and what modulates the ring modulates those too: the hidden node
// is left out of the middle, so the ring's own lanes and an LFO's on it sit with the modules.
void addMacroSnapshotEdges(juce::AudioProcessorGraph& graph, OwnershipGraph& input) {
    std::map<juce::String, std::vector<juce::String>> modulesOf; // by the hidden node
    for (auto* node : graph.getNodes())
        if (const auto* snapshots = snapshotsOf(node->getProcessor());
            snapshots != nullptr && snapshots->macro() != nullptr)
            for (const auto& member : snapshots->macro()->members())
                modulesOf[node->properties["uuid"].toString()].push_back(member);
    if (modulesOf.empty())
        return;
    std::vector<std::pair<juce::String, juce::String>> edges;
    const auto addModules = [&](const juce::String& from, const juce::String& map) {
        for (const auto& member : modulesOf.at(map))
            if (modulesOf.count(member) == 0) // an inner macro's modules are the outer one's as well
                edges.push_back({from, member});
    };
    for (const auto& edge : input.modEdges)
        if (modulesOf.count(edge.second) != 0)
            addModules(edge.first, edge.second);
        else
            edges.push_back(edge);
    for (const auto& [map, modules] : modulesOf)
        addModules(map, map);
    input.modEdges = std::move(edges);
}

// The cable that carries a signal over to a sidechain key. A key inside a macro is reached through the macros' ports:
// the ports the signal leaves by stay with its source, the ones it enters by with the module it keys, so the crossing
// is the one cable between them.
bool crossesIntoAKey(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables,
                     const juce::AudioProcessorGraph::Connection& c) {
    const auto processorOf = [&graph](juce::AudioProcessorGraph::NodeID id) {
        auto* node = graph.getNodeForId(id);
        return node != nullptr ? node->getProcessor() : nullptr;
    };
    if (c.destination.isMIDI() || dynamic_cast<MacroInletModule*>(processorOf(c.source.nodeID)) != nullptr ||
        dynamic_cast<MacroOutletModule*>(processorOf(c.destination.nodeID)) != nullptr)
        return false;
    const auto pin = resolveThroughPorts(graph, cables, c.destination);
    const auto* module = dynamic_cast<ModuleBase*>(processorOf(pin.nodeID));
    return module != nullptr && module->sidechainKeyIndexOf(pin.channelIndex) >= 0;
}

// A group is a track's when it holds that track's channel strip, by the mixer's link, so who else plays into the chain
// changes nothing. Several tracks reaching the strip: the one whose Track In is in the group too, else the first in
// timeline order.
void addGroups(juce::AudioProcessorGraph& graph, const TimelineDoc& doc, const MacroSet& macros,
               OwnershipGraph& input) {
    if (macros.getAll().empty())
        return;
    const TrackChannelLinkMap links(graph);
    std::vector<std::pair<TrackId, juce::String>> strips;
    for (const auto& track : doc.getTracks())
        if (const auto info = links.resolve(doc, track.id); info.hasChannel)
            strips.push_back({track.id, info.stripUuid});
    for (const auto& macro : macros.getAll()) {
        TrackId owner;
        for (const auto& [track, strip] : strips) {
            if (!macro.hasMember(strip))
                continue;
            const bool ownsTrackIn = macro.hasMember(doc.getTrack(track)->bindingUuid);
            if (!owner.isValid() || ownsTrackIn)
                owner = track;
            if (ownsTrackIn)
                break;
        }
        input.groups.push_back({macro.id, macro.parentId, macro.members, owner});
    }
}

} // namespace

LaneHomeModel::LaneHomeModel(AudioEngine& engine, TimelineDoc& doc, const MacroSet& macros)
    : engine_(engine)
    , doc_(doc)
    , macros_(macros) {}

OwnershipGraph LaneHomeModel::graphInput(const MacroSet& macros) const {
    auto& graph = engine_.getGraph();
    OwnershipGraph input;
    // The same edges auto-arrange flattens the canvas into (GraphEditorAutoArrange.cpp): every cable is a flow
    // edge (except into a key, and those touching an LFO/Attenuverter, see controlNodes), every modulation routing a
    // mod edge.
    std::map<juce::uint32, juce::String> keyOf;
    addNodes(graph, input, keyOf);
    const ConnectionIndex cables(graph);
    for (const auto& conn : cables.all()) {
        const auto from = keyOf.find(conn.source.nodeID.uid);
        const auto to = keyOf.find(conn.destination.nodeID.uid);
        if (from != keyOf.end() && to != keyOf.end())
            (crossesIntoAKey(graph, cables, conn) ? input.keyEdges : input.flowEdges)
                .push_back({from->second, to->second});
    }
    for (const auto& r : engine_.getModulationRoutings()) {
        const auto from = keyOf.find(r.sourceNodeID.uid);
        const auto to = keyOf.find(r.destNodeID.uid);
        if (r.hasSource && r.hasDest && from != keyOf.end() && to != keyOf.end())
            input.modEdges.push_back({from->second, to->second});
    }
    addMacroSnapshotEdges(graph, input);
    addGroups(graph, doc_, macros, input);
    return input;
}

std::vector<std::pair<TrackId, juce::String>> LaneHomeModel::trackStarts() const {
    std::vector<std::pair<TrackId, juce::String>> starts;
    for (const auto& track : doc_.getTracks())
        if (track.bindingUuid.isNotEmpty())
            starts.push_back({track.id, track.bindingUuid});
    return starts;
}

LaneHomeModel::Resolved LaneHomeModel::resolve() const {
    Resolved out;
    out.starts = trackStarts();
    out.homes = resolveLaneHomes(graphInput(macros_), out.starts);
    return out;
}

std::map<juce::String, TrackId> LaneHomeModel::trackHomes() const {
    auto homes = destinations(macros_);
    for (auto it = homes.begin(); it != homes.end();)
        it = it->second.isValid() ? std::next(it) : homes.erase(it);
    return homes;
}

std::map<juce::String, TrackId> LaneHomeModel::cableOwners() const {
    return resolveTrackOwners(graphInput(macros_), trackStarts());
}

LaneHomeModel::Destinations LaneHomeModel::destinations(const MacroSet& macros) const {
    Destinations out;
    for (const auto& [node, home] : resolveLaneHomes(graphInput(macros), trackStarts()))
        out[node] = home.home.kind == LaneHome::Kind::Track ? home.home.track : TrackId{};
    return out;
}

TrackId LaneHomeModel::automationTrack() {
    for (const auto& track : doc_.getTracks())
        if (track.kind == TrackKind::Automation)
            return track.id;
    return doc_.addTrack(TrackKind::Automation, "Automation");
}

TrackId LaneHomeModel::trackForNewLane(const juce::String& nodeUuid) {
    const auto homes = destinations(macros_);
    if (const auto found = homes.find(nodeUuid); found != homes.end() && found->second.isValid())
        return found->second;
    return automationTrack();
}

// A node the graph does not hold has no destination, so its lanes stay where they are.
void LaneHomeModel::moveLanes(const LaneFilter& shouldMove, const Destinations& homes) {
    std::vector<std::pair<LaneId, TrackId>> moves;
    std::vector<TrackId> sources;
    for (const auto& track : doc_.getTracks())
        for (const auto& lane : track.lanes) {
            const auto home = homes.find(lane.nodeUuid);
            if (home == homes.end() || !shouldMove(track, lane.nodeUuid))
                continue;
            const bool patch = !home->second.isValid();
            if (patch ? track.kind == TrackKind::Automation : home->second == track.id)
                continue;
            moves.push_back({lane.id, home->second});
            sources.push_back(track.id);
        }
    // One notification for the whole move, so the lanes are never laid out half moved.
    const TimelineDoc::NotificationBatch batch(doc_);
    for (const auto& [lane, dest] : moves)
        if (const auto target = dest.isValid() ? dest : automationTrack(); target.isValid())
            doc_.moveLaneToTrack(lane, target);

    for (const auto id : sources)
        if (const auto* track = doc_.getTrack(id);
            track != nullptr && track->kind == TrackKind::Automation && track->lanes.empty() && track->clips.empty())
            doc_.removeTrack(id);
}

// A lane on a real track was put there (by an edit, or by hand with "Move to track"), so only the unassigned ones move.
void LaneHomeModel::moveUnassignedLanesHome() {
    moveLanes([](const Track& track, const juce::String&) { return track.kind == TrackKind::Automation; },
              destinations(macros_));
}

std::function<void()> LaneHomeModel::prepareRehome(const juce::var& macrosBefore) {
    const auto hasLanes = [](const Track& track) { return !track.lanes.empty(); };
    const auto& tracks = doc_.getTracks();
    if (std::none_of(tracks.begin(), tracks.end(), hasLanes))
        return {};
    MacroSet previous;
    const bool overridden = !macrosBefore.isVoid() && previous.fromVar(macrosBefore);
    return [this, before = destinations(overridden ? previous : macros_)] {
        const auto after = destinations(macros_);
        moveLanes(
            [&before, &after](const Track&, const juce::String& node) {
                const auto was = before.find(node);
                const auto now = after.find(node);
                return was != before.end() && now != after.end() && was->second != now->second;
            },
            after);
    };
}

} // namespace synth
