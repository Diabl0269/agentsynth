// CompareChannels.cpp -- which channels an edited module can be compared with. CompareChannels.h.
#include "CompareChannels.h"

#include "AudioEngine/ConnectionIndex.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/DrumSequencer/DrumSequencerModule.h"
#include "Modules/MasterModule.h"
#include "Modules/Sequencer/SequencerModuleBase.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Timeline/TrackFolders.h"
#include "Transport/TransportDoc.h"
#include <algorithm>
#include <map>
#include <set>

namespace synth {

namespace {
using NodeID = juce::AudioProcessorGraph::NodeID;
using NodeSet = std::set<NodeID>;

template <typename M>
M* processorAs(juce::AudioProcessorGraph& graph, NodeID id) {
    auto* node = graph.getNodeForId(id);
    return node != nullptr ? dynamic_cast<M*>(node->getProcessor()) : nullptr;
}

enum class Way { Up, Down };

// Every node the signal comes from (Up) or goes to (Down), `start` left out. `goPast` says whether to look behind a
// node that was reached.
template <typename GoPast>
NodeSet signalReach(juce::AudioProcessorGraph& graph, const ConnectionIndex& cables, NodeID start, Way way,
                    GoPast&& goPast) {
    NodeSet reached;
    std::vector<NodeID> todo{start};
    while (!todo.empty()) {
        const auto at = todo.back();
        todo.pop_back();
        for (const auto& cable : way == Way::Up ? cables.into(at) : cables.outOf(at)) {
            const auto next = way == Way::Up ? cable.source.nodeID : cable.destination.nodeID;
            if (next == start || reached.count(next) != 0 || !isSignalEdge(graph, cables, cable))
                continue;
            reached.insert(next);
            if (goPast(next))
                todo.push_back(next);
        }
    }
    return reached;
}

struct Lookup {
    juce::AudioProcessorGraph& graph;
    const TimelineDoc& doc;
    const ConnectionIndex cables;
    const MixerSnapshot mixer;
    std::map<juce::String, const Track*> trackByBinding;

    Lookup(juce::AudioProcessorGraph& g, const TimelineDoc& d, const MacroSet& macros)
        : graph(g)
        , doc(d)
        , cables(g)
        , mixer(buildMixerSnapshot(g, d, macros)) {
        for (const auto& track : doc.getTracks())
            if (track.bindingUuid.isNotEmpty())
                trackByBinding.emplace(track.bindingUuid, &track);
    }

    bool isStrip(NodeID id) const { return processorAs<ChannelStripModule>(graph, id) != nullptr; }

    // What makes this channel sound: the tracks playing into it, and whether a sequencer that is on does.
    struct Drivers {
        std::vector<const Track*> tracks;
        bool sequencer = false;
    };
    Drivers driversOf(NodeID strip) const {
        Drivers drivers;
        for (const auto id : signalReach(graph, cables, strip, Way::Up, [&](NodeID n) { return !isStrip(n); })) {
            auto* node = graph.getNodeForId(id);
            if (node == nullptr)
                continue;
            if (const auto found = trackByBinding.find(node->properties["uuid"].toString());
                found != trackByBinding.end())
                drivers.tracks.push_back(found->second);
            auto* processor = node->getProcessor();
            if (dynamic_cast<SequencerModuleBase*>(processor) != nullptr ||
                dynamic_cast<DrumSequencerModule*>(processor) != nullptr) {
                auto& sequencer = static_cast<ModuleBase&>(*processor);
                drivers.sequencer |= !sequencer.isBypassed() && !(sequencer.hasMuteParameter() && sequencer.isMuted());
            }
        }
        return drivers;
    }
};

bool overlaps(const BeatSpan& a, const BeatSpan& b) { return a.start < b.end && b.start < a.end; }

std::vector<BeatSpan> audibleClips(const TimelineDoc& doc, const Track& track) {
    std::vector<BeatSpan> spans;
    if (isMutedWithFolder(doc, track))
        return spans;
    for (const auto& clip : track.clips)
        if (!clip.muted && clip.lengthBeats > 0.0)
            spans.push_back({clip.startBeat, clip.startBeat + clip.lengthBeats});
    return spans;
}

// When a channel has to sound to count as playing together. Empty = any time will do.
std::vector<BeatSpan> spansToMeet(const Lookup& at, const NodeSet& editedStrips,
                                  const std::optional<BeatSpan>& locators) {
    if (locators.has_value())
        return {*locators};
    std::vector<BeatSpan> spans;
    for (const auto strip : editedStrips)
        for (const auto* track : at.driversOf(strip).tracks) {
            const auto clips = audibleClips(at.doc, *track);
            spans.insert(spans.end(), clips.begin(), clips.end());
        }
    return spans;
}

bool playsDuring(const Lookup& at, NodeID strip, const std::vector<BeatSpan>& spans) {
    auto* module = processorAs<ChannelStripModule>(at.graph, strip);
    if (module == nullptr || module->isMuted())
        return false;
    const auto drivers = at.driversOf(strip);
    if (drivers.sequencer)
        return true;
    for (const auto* track : drivers.tracks)
        for (const auto& clip : audibleClips(at.doc, *track))
            if (spans.empty() ||
                std::any_of(spans.begin(), spans.end(), [&](const BeatSpan& span) { return overlaps(clip, span); }))
                return true;
    return false;
}

// Only the channels that are listed on their own, in that order, each once.
std::vector<juce::String> listedAmong(const std::vector<CompareRow>& tracks, const std::set<juce::String>& wanted) {
    std::vector<juce::String> strips;
    for (const auto& row : tracks)
        if (wanted.count(row.id) != 0)
            strips.push_back(row.id);
    return strips;
}

void addGroup(CompareChannels& result, CompareRow row, const std::set<juce::String>& wanted) {
    row.strips = listedAmong(result.tracks, wanted);
    if (!row.strips.empty())
        result.groups.push_back(std::move(row));
}

void addFolders(CompareChannels& result, const Lookup& at) {
    for (const auto& folder : at.doc.getTracks()) {
        if (folder.kind != TrackKind::Folder)
            continue;
        std::set<juce::String> inside;
        for (const auto& column : at.mixer.columns)
            for (const auto id : column.feedingTracks)
                if (const auto* track = at.doc.getTrack(id); track != nullptr && track->folder == folder.id)
                    inside.insert(column.uuid);
        addGroup(result,
                 {CompareRow::Kind::Folder,
                  "folder:" + juce::String((juce::int64)folder.id.value),
                  folder.name,
                  juce::Colour(folder.colourArgb),
                  {}},
                 inside);
    }
}

void addBuses(CompareChannels& result, const Lookup& at) {
    std::set<NodeID> buses;
    for (const auto& column : at.mixer.columns)
        if (column.kind == MixerColumn::Kind::Bus)
            buses.insert(column.nodeId);
    for (const auto& column : at.mixer.columns) {
        if (column.kind != MixerColumn::Kind::Bus)
            continue;
        // A bus inside this one is opened up too; a track's strip is where its sound starts.
        std::set<juce::String> inside;
        for (const auto id : signalReach(at.graph, at.cables, column.nodeId, Way::Up,
                                         [&](NodeID n) { return !at.isStrip(n) || buses.count(n) != 0; }))
            if (at.isStrip(id))
                inside.insert(at.graph.getNodeForId(id)->properties["uuid"].toString());
        addGroup(result, {CompareRow::Kind::Bus, column.uuid, column.name, column.colour, {}}, inside);
    }
}
} // namespace

std::optional<BeatSpan> setLocators(const TransportDoc& transport) {
    const TransportDoc fresh;
    const bool moved = !juce::exactlyEqual(transport.loopStartBeat, fresh.loopStartBeat) ||
                       !juce::exactlyEqual(transport.loopEndBeat, fresh.loopEndBeat);
    if (transport.loopEndBeat <= transport.loopStartBeat || !(transport.loopEnabled || moved))
        return std::nullopt;
    return BeatSpan{transport.loopStartBeat, transport.loopEndBeat};
}

CompareChannels findCompareChannels(juce::AudioProcessorGraph& graph, const TimelineDoc& doc, const MacroSet& macros,
                                    NodeID edited, const std::optional<BeatSpan>& locators) {
    CompareChannels result;
    if (graph.getNodeForId(edited) == nullptr)
        return result;
    const Lookup at(graph, doc, macros);
    const auto everywhere = [](NodeID) { return true; };
    const auto downstream = signalReach(graph, at.cables, edited, Way::Down, everywhere);

    NodeSet editedStrips;
    bool onMaster = processorAs<MasterModule>(graph, edited) != nullptr;
    for (const auto id : signalReach(graph, at.cables, edited, Way::Down, [&](NodeID n) { return !at.isStrip(n); }))
        if (at.isStrip(id))
            editedStrips.insert(id);
    NodeSet feeders = signalReach(graph, at.cables, edited, Way::Up, everywhere);
    for (const auto strip : editedStrips)
        for (const auto id : signalReach(graph, at.cables, strip, Way::Up, everywhere))
            feeders.insert(id);
    // An EQ after every strip, with nothing but the output behind it, is on the master.
    onMaster |=
        editedStrips.empty() && std::any_of(feeders.begin(), feeders.end(), [&](NodeID id) { return at.isStrip(id); });
    result.noSingleChannel = !onMaster && editedStrips.size() != 1;

    std::set<juce::String> together;
    const auto spans = spansToMeet(at, editedStrips, locators);
    for (const auto& column : at.mixer.columns) {
        if (editedStrips.size() == 1 && column.nodeId == *editedStrips.begin())
            result.editedName = column.name;
        if (onMaster && column.kind == MixerColumn::Kind::Master)
            result.editedName = column.name;
        if (downstream.count(column.nodeId) != 0 && editedStrips.count(column.nodeId) == 0 && column.uuid.isNotEmpty())
            result.playsInto.push_back(column.uuid);
        if (column.kind != MixerColumn::Kind::Strip || downstream.count(column.nodeId) != 0 || column.uuid.isEmpty())
            continue;
        result.tracks.push_back({CompareRow::Kind::Track, column.uuid, column.name, column.colour, {column.uuid}});
        if (feeders.count(column.nodeId) == 0 && playsDuring(at, column.nodeId, spans))
            together.insert(column.uuid);
    }
    result.playingTogether = listedAmong(result.tracks, together);
    addFolders(result, at);
    addBuses(result, at);
    return result;
}

} // namespace synth
