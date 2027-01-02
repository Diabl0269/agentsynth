#include "MacroSnapshotLatch.h"

#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/MacroSnapshots.h"
#include <algorithm>
#include <map>

namespace synth {

// A ring's cable is rendered with the graph, so its value here is the one of the previous pass: one block late, and the
// same whether the graph renders on one thread or on the track workers. An inner map's ring may be among what an outer
// one drives, so it is blended first; ModuleBase::playSnapshots leaves that to this place.
void MacroSnapshotLatch::play(int numSamples) const noexcept {
    for (const auto& map : maps) {
        auto& snapshots = *map.snapshots;
        if (auto* share = snapshots.share())
            share->blend().process({}, numSamples);
        snapshots.macro()->ring().set(snapshots.blend().currentRing(), snapshots.is3D());
    }
}

// Read from the nodes alone, never from the MacroSet: a bounce, a session in a plugin host and a test have no macros,
// only the graph. How many maps list a map is how deep it is nested; a map only follows shallower ones, so a list that
// names itself in a circle (a damaged file) cannot make two maps follow each other.
std::unique_ptr<MacroSnapshotLatch> linkMacroSnapshots(juce::AudioProcessorGraph& graph) {
    auto latch = std::make_unique<MacroSnapshotLatch>();
    std::map<juce::String, std::vector<ModuleSnapshots*>> mapsOf; // by member
    std::vector<std::pair<juce::String, ModuleSnapshots*>> modules;
    for (auto* node : graph.getNodes()) {
        auto* snapshots = snapshotsOf(node->getProcessor());
        if (snapshots == nullptr)
            continue;
        const auto uuid = node->properties["uuid"].toString();
        modules.emplace_back(uuid, snapshots);
        if (snapshots->macro() == nullptr)
            continue;
        latch->maps.push_back({node, snapshots});
        for (const auto& member : snapshots->macro()->members())
            mapsOf[member].push_back(snapshots);
    }
    std::map<const ModuleSnapshots*, size_t> depth;
    for (const auto& [uuid, snapshots] : modules)
        if (const auto found = mapsOf.find(uuid); snapshots->macro() != nullptr)
            depth[snapshots] = found != mapsOf.end() ? found->second.size() : 0;
    const auto shallower = [&depth](const ModuleSnapshots* a, const ModuleSnapshots* b) { return depth[a] < depth[b]; };
    std::stable_sort(latch->maps.begin(), latch->maps.end(),
                     [&](const auto& a, const auto& b) { return shallower(a.snapshots, b.snapshots); });
    for (const auto& [uuid, snapshots] : modules) {
        std::vector<ModuleSnapshots*> leaders;
        if (const auto found = mapsOf.find(uuid); uuid.isNotEmpty() && found != mapsOf.end())
            leaders = found->second;
        if (snapshots->macro() != nullptr)
            std::erase_if(leaders, [&](const auto* leader) { return !shallower(leader, snapshots); });
        std::stable_sort(leaders.begin(), leaders.end(), [&](const auto* a, const auto* b) { return shallower(b, a); });
        snapshots->setLeaders(uuid, leaders);
    }
    for (const auto& map : latch->maps)
        map.snapshots->macro()->ring().set(map.snapshots->currentRing(), map.snapshots->is3D());
    return latch;
}

} // namespace synth
