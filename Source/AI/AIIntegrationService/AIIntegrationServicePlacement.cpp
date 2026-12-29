// Concern: where a plan's new part goes (docs/ai/timeline-ops.md#where-a-new-part-goes): the project as PlanPlacement
// reads it, and the second tracks a "New track" choice makes before the plan runs.
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/PlanRevert/PlanPlacement.h"
#include "AIIntegrationServiceInternal.h"
#include "Modules/MasterModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "Timeline/TimelineOpsClear.h"

#include <algorithm>
#include <map>

namespace synth::projectedit {

namespace {

using Graph = juce::AudioProcessorGraph;

struct Cables {
    std::map<juce::uint32, std::set<juce::uint32>> out;
    std::map<juce::uint32, std::set<juce::uint32>> in;
};

Cables cablesOf(const Graph& graph) {
    Cables cables;
    for (const auto& c : graph.getConnections()) {
        cables.out[c.source.nodeID.uid].insert(c.destination.nodeID.uid);
        cables.in[c.destination.nodeID.uid].insert(c.source.nodeID.uid);
    }
    return cables;
}

// Every module a track's notes and sound run through, up to and without the Master.
std::set<juce::uint32> playedFrom(const Graph& graph, const Cables& cables, juce::uint32 start) {
    std::set<juce::uint32> seen;
    std::vector<juce::uint32> pending{start};
    while (!pending.empty()) {
        const auto uid = pending.back();
        pending.pop_back();
        const auto* node = graph.getNodeForId(Graph::NodeID(uid));
        if (node == nullptr || dynamic_cast<MasterModule*>(node->getProcessor()) != nullptr || !seen.insert(uid).second)
            continue;
        if (const auto next = cables.out.find(uid); next != cables.out.end())
            pending.insert(pending.end(), next->second.begin(), next->second.end());
    }
    return seen;
}

// Adds what only feeds `modules` (an LFO, its attenuverter), until nothing more does.
void addFeeders(const Cables& cables, std::set<juce::uint32>& modules) {
    for (bool changed = true; changed;) {
        changed = false;
        for (const auto& [uid, outs] : cables.out)
            if (modules.count(uid) == 0 &&
                std::all_of(outs.begin(), outs.end(), [&modules](auto to) { return modules.count(to) > 0; }))
                changed = modules.insert(uid).second || changed;
    }
}

juce::uint32 nodeOfUuid(const Graph& graph, const juce::String& uuid) {
    if (uuid.isNotEmpty())
        for (auto* node : graph.getNodes())
            if (node->properties["uuid"].toString() == uuid)
                return node->nodeID.uid;
    return 0;
}

// Its role when the name does not say, and why its sound cannot be copied, from the modules it plays.
void readModules(const Graph& graph, planplace::TrackInfo& info) {
    for (const auto uid : info.modules) {
        const auto* node = graph.getNodeForId(Graph::NodeID(uid));
        if (node == nullptr || node->getProcessor() == nullptr)
            continue;
        info.moduleUuids.insert(node->properties["uuid"].toString());
        if (dynamic_cast<HostedPluginModule*>(node->getProcessor()) != nullptr)
            info.cannotCopy = info.name + " plays a plugin, and its sound cannot be copied to a second track";
        if (info.role == planplace::Role::unknown &&
            AIStateMapper::getFactoryTypeName(node->getProcessor()) == "Drum Kit")
            info.role = planplace::Role::drums;
    }
    info.moduleUuids.erase(juce::String());
}

} // namespace

planplace::Project describeProject(const TimelineDoc& doc, const juce::AudioProcessorGraph& graph,
                                   const TimelineOpsHost* host) {
    planplace::Project project;
    project.maxTracks = TimelineDoc::kMaxTracks;
    if (host != nullptr && host->tempoMap() != nullptr)
        project.meter = *host->tempoMap();
    for (auto* node : graph.getNodes())
        project.liveModules.insert(node->nodeID.uid);
    const auto cables = cablesOf(graph);
    std::map<juce::uint32, int> players; // how many tracks play each module
    for (const auto& track : doc.getTracks()) {
        planplace::TrackInfo info;
        info.name = track.name;
        info.midi = track.kind == TrackKind::Midi;
        info.automation = track.kind == TrackKind::Automation;
        info.frozen = track.freeze.active();
        info.role = planplace::roleOfName(track.name);
        for (const auto& clip : track.clips)
            if (info.midi && !clip.notes.empty())
                info.notes.push_back({clip.startBeat, clip.startBeat + clip.lengthBeats});
        const auto start = nodeOfUuid(graph, track.bindingUuid);
        if (start != 0)
            info.modules = playedFrom(graph, cables, start);
        else if (info.midi)
            info.cannotCopy = info.name + " has no sound of its own, so a second track would be silent";
        for (const auto uid : info.modules)
            ++players[uid];
        project.tracks.push_back(std::move(info));
    }
    for (auto& info : project.tracks) {
        for (auto it = info.modules.begin(); it != info.modules.end();)
            it = players[*it] > 1 ? info.modules.erase(it) : std::next(it);
        if (!info.modules.empty())
            addFeeders(cables, info.modules);
        readModules(graph, info);
        if (host == nullptr || !host->canDuplicateTracks())
            info.cannotCopy = "A second track with the same sound cannot be made here";
    }
    return project;
}

juce::String makeCopies(const std::vector<planplace::Copy>& copies, const TimelineDoc& doc, TimelineOpsHost& host) {
    // The sources by id first: each copy lands right below its source and moves the rows after it.
    std::vector<std::pair<TrackId, juce::String>> jobs;
    for (const auto& copy : copies)
        if (copy.source >= 0 && copy.source < (int)doc.getTracks().size())
            jobs.emplace_back(doc.getTracks()[(size_t)copy.source].id, copy.name);
    for (const auto& [source, name] : jobs)
        if (!host.duplicateTrackSound(source, name))
            return "The track " + name + " could not be made, so nothing was applied.";
    return {};
}

juce::String describeCopies(const std::vector<planplace::Copy>& copies, const TimelineDoc& doc) {
    juce::StringArray parts;
    for (const auto& copy : copies)
        if (copy.source >= 0 && copy.source < (int)doc.getTracks().size())
            parts.add("adds a track \"" + copy.name + "\" with the sound of \"" +
                      doc.getTracks()[(size_t)copy.source].name + "\"");
    return parts.joinIntoString("; ");
}

// The doc side only, as every stand-in build: no cards, no wiring. The copy starts empty and sits below its source.
bool StandInHost::duplicateTrackSound(TrackId source, const juce::String& name) {
    const auto copy = doc_.duplicateTrack(source, name, 0xff808080, {});
    return copy.isValid() && emptyCopiedTrack(doc_, copy);
}

} // namespace synth::projectedit

namespace synth {

const TempoMapData* AIIntegrationService::tempoMap() const {
    return timelineOpsHost != nullptr ? timelineOpsHost->tempoMap() : nullptr;
}

planplace::Project AIIntegrationService::describeProjectForPlacement() const {
    return timelineDoc != nullptr ? projectedit::describeProject(*timelineDoc, audioGraph, timelineOpsHost)
                                  : planplace::Project();
}

planplace::Placement AIIntegrationService::placementOf(const juce::var& plan, const planplace::Request& request) const {
    return planplace::placePlan(plan, describeProjectForPlacement(), request);
}

// Reads the request once per plan, so a preview and its apply place by the same words. Null without a request, or in a
// build with no timeline to place anything on. `doc` and `graph` are the project the plan is read against; both outlive
// the plan.
std::shared_ptr<const planplace::Placement>
AIIntegrationService::placeWith(projectedit::Plan& plan, const planplace::Request* request, const TimelineDoc& doc,
                                const juce::AudioProcessorGraph& graph) const {
    if (request == nullptr || timelineDoc == nullptr)
        return nullptr;
    auto placed = std::make_shared<planplace::Placement>();
    plan.place = [this, &plan, &doc, &graph, placed, request = *request](const juce::var& repaired) {
        *placed = planplace::placePlan(repaired, projectedit::describeProject(doc, graph, timelineOpsHost), request);
        plan.copies = placed->copies;
        return placed->plan;
    };
    return placed;
}

} // namespace synth
