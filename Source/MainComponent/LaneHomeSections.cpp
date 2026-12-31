// LaneHomeSections.cpp -- the headings of the Patch section: the lanes no track plays, grouped by the home
// synth::resolveLaneHomes gives their module and named after it (docs/timeline/patch-section.md).
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ModuleTitle.h"
#include "LaneHomeModel.h"
#include "MacroSet.h"
#include "MainComponentInternal.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include <algorithm>

namespace synth {

namespace {

using ui::PatchSection;

// The graph's nodes by the key the homes are listed under.
class Nodes {
public:
    Nodes(juce::AudioProcessorGraph& graph, const MacroSet& macros)
        : macros_(macros) {
        for (auto* node : graph.getNodes())
            if (node != nullptr)
                byKey_[::detail::ownershipKey(*node)] = node;
    }

    juce::String title(const juce::String& key) const {
        const auto found = byKey_.find(key);
        return found != byKey_.end() ? moduleTitle(*found->second) : juce::String();
    }
    /** A voice is named after its group, else after its first module's card. */
    juce::String voiceName(const juce::String& start) const {
        const auto* group = macros_.findByMember(start);
        return group != nullptr && group->name.isNotEmpty() ? group->name : title(start);
    }
    bool isMaster(const juce::String& key) const {
        const auto found = byKey_.find(key);
        if (found == byKey_.end())
            return false;
        auto* processor = found->second->getProcessor();
        if (auto* module = dynamic_cast<ModuleBase*>(processor))
            return module->getModuleType() == ModuleType::Master;
        return dynamic_cast<juce::AudioProcessorGraph::AudioGraphIOProcessor*>(processor) != nullptr;
    }
    bool isHidden(const juce::String& key) const {
        const auto found = byKey_.find(key);
        if (found == byKey_.end())
            return true;
        auto* module = dynamic_cast<ModuleBase*>(found->second->getProcessor());
        return module != nullptr && module->getModuleType() == ModuleType::Attenuverter;
    }

private:
    const MacroSet& macros_;
    std::map<juce::String, juce::AudioProcessorGraph::Node*> byKey_;
};

const juce::String kMasterKey = "bus:master";

juce::String sectionKey(const LaneHome& home, const Nodes& nodes) {
    switch (home.kind) {
    case LaneHome::Kind::Voice:
        return "voice:" + home.start;
    case LaneHome::Kind::Shared:
        return "shared";
    case LaneHome::Kind::Bus:
        return nodes.isMaster(home.start) ? kMasterKey : "bus:" + home.start;
    case LaneHome::Kind::Track:
        break;
    }
    return {};
}

PatchSection headingFor(const LaneHome& home, const Nodes& nodes) {
    PatchSection section;
    section.key = sectionKey(home, nodes);
    if (home.kind == LaneHome::Kind::Voice) {
        section.kind = PatchSection::Kind::Voice;
        section.name = nodes.voiceName(home.start);
    } else if (home.kind == LaneHome::Kind::Shared) {
        section.kind = PatchSection::Kind::Shared;
        section.name = "Shared";
    } else {
        section.kind = PatchSection::Kind::Bus;
        section.name = section.key == kMasterKey ? juce::String("Master") : nodes.title(home.start);
    }
    return section;
}

// The modules under `section` (its own start first) and, for Shared, who plays them.
void fillModules(PatchSection& section, const LaneHomeModel::Resolved& resolved, const Nodes& nodes,
                 const TimelineDoc& doc) {
    for (const auto& [key, home] : resolved.homes) {
        if (sectionKey(home.home, nodes) != section.key || nodes.isHidden(key))
            continue;
        const bool isStart = home.home.start == key;
        section.chain.insert(isStart ? 0 : -1, nodes.title(key));
        if (section.kind != PatchSection::Kind::Shared)
            continue;
        for (const int index : home.trackStartIndices)
            if (const auto* track = doc.getTrack(resolved.starts[static_cast<size_t>(index)].first))
                section.users.addIfNotAlreadyThere(track->name);
        for (const auto& voice : home.voices)
            section.users.addIfNotAlreadyThere(nodes.voiceName(voice));
    }
}

// Voices by name, then Shared, then Master and the buses.
bool comesBefore(const PatchSection& a, const PatchSection& b) {
    if (a.kind != b.kind)
        return a.kind < b.kind;
    if ((a.key == kMasterKey) != (b.key == kMasterKey))
        return a.key == kMasterKey;
    const int byName = a.name.compareNatural(b.name);
    return byName != 0 ? byName < 0 : a.key < b.key;
}

} // namespace

std::vector<ui::PatchSection> LaneHomeModel::patchSections() const {
    const auto& tracks = doc_.getTracks();
    const auto patch = std::find_if(tracks.begin(), tracks.end(),
                                    [](const Track& track) { return track.kind == TrackKind::Automation; });
    if (patch == tracks.end() || patch->lanes.empty())
        return {};
    const auto resolved = resolve();
    const Nodes nodes(engine_.getGraph(), macros_);
    std::map<juce::String, PatchSection> byKey;
    for (const auto& lane : patch->lanes) {
        const auto home = resolved.homes.find(lane.nodeUuid);
        if (home == resolved.homes.end() || home->second.home.kind == LaneHome::Kind::Track)
            continue;
        // An amount lane left without a target would be headed by its hidden attenuverter; it stands bare instead,
        // with the other lanes whose module is gone.
        if (nodes.isHidden(home->second.home.start))
            continue;
        const auto key = sectionKey(home->second.home, nodes);
        if (byKey.count(key) == 0)
            byKey[key] = headingFor(home->second.home, nodes);
        byKey[key].lanes.push_back(lane.id);
    }
    std::vector<PatchSection> sections;
    for (auto& [key, section] : byKey) {
        fillModules(section, resolved, nodes, doc_);
        sections.push_back(std::move(section));
    }
    std::sort(sections.begin(), sections.end(), comesBefore);
    return sections;
}

std::map<LaneId, juce::String> LaneHomeModel::sharedLaneUsers() const {
    std::map<LaneId, juce::String> users;
    const auto& tracks = doc_.getTracks();
    if (std::none_of(tracks.begin(), tracks.end(),
                     [](const Track& track) { return track.kind != TrackKind::Automation && !track.lanes.empty(); }))
        return users;
    const auto resolved = resolve();
    for (const auto& track : tracks) {
        if (track.kind == TrackKind::Automation)
            continue;
        for (const auto& lane : track.lanes) {
            const auto home = resolved.homes.find(lane.nodeUuid);
            if (home == resolved.homes.end())
                continue;
            juce::StringArray others;
            for (const int index : home->second.trackStartIndices) {
                const auto id = resolved.starts[static_cast<size_t>(index)].first;
                if (const auto* other = doc_.getTrack(id); other != nullptr && id != track.id)
                    others.add(other->name);
            }
            if (!others.isEmpty())
                users[lane.id] = others.joinIntoString(", ");
        }
    }
    return users;
}

} // namespace synth
