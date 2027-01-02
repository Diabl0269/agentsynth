#include "MacroPortMotion.h"

#include "MacroSet.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/GraphCanvasHost.h"
#include "UI/Graph/GraphEditor/GraphEditorTypes.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"

#include <algorithm>
#include <set>

namespace macro_port_motion {

void run(GraphCanvasHost& host, const std::vector<juce::AudioProcessorGraph::NodeID>& leaving, bool dissolving,
         const std::function<void()>& change) {
    const auto cablesBefore = host.snapshotCablesForRetract();
    const auto hullsBefore = host.snapshotPaintedHulls();
    std::set<juce::uint32> cardsBefore;
    for (const auto* card : host.modules())
        cardsBefore.insert(card->getNodeId().uid);

    {
        CardGlideAnimator::Scope glide(host.cardGlide());
        if (dissolving)
            host.cardGlide().noteMacroBorders();
        for (const auto id : leaving)
            if (auto* card = host.moduleComponentFor(id))
                host.cardGlide().noteExit(card, id.uid);
        change();
        for (auto* card : host.modules())
            if (cardsBefore.count(card->getNodeId().uid) == 0)
                host.cardGlide().noteEnter(card, card->getNodeId().uid);
    }

    // The cards' motion is armed (the Scope above closed), so the cables can take their turn around it.
    host.retractCablesGoneSince(cablesBefore, /*growAdded=*/true);
    host.glideHullsFrom(hullsBefore);
}

void ghostLeaving(GraphCanvasHost& host, const std::vector<juce::AudioProcessorGraph::NodeID>& leaving,
                  const std::function<void()>& change) {
    CardGlideAnimator::Scope glide(host.cardGlide());
    host.cardGlide().noteMacroBorders();
    for (const auto id : leaving)
        if (auto* card = host.moduleComponentFor(id))
            host.cardGlide().noteExit(card, id.uid);
    change();
}

void runCut(GraphCanvasHost& host, const std::function<void()>& change) {
    std::set<juce::String> jackUuids;
    for (const auto& macro : host.getMacros().getAll())
        for (const auto& port : macro.ports)
            jackUuids.insert(port.nodeUuid);
    std::vector<juce::AudioProcessorGraph::NodeID> jacks;
    for (auto* node : host.graph().getNodes())
        if (jackUuids.count(node->properties["uuid"].toString()) > 0)
            jacks.push_back(node->nodeID);
    run(host, jacks, /*dissolving=*/false, [&] {
        change();
        host.repaintCanvas(); // drops the cable memo before the cables are diffed
    });
}

void runBesideUnfold(GraphCanvasHost& host, const std::vector<juce::AudioProcessorGraph::NodeID>& leaving,
                     const std::function<void()>& change) {
    if (leaving.empty()) {
        change();
        return;
    }
    auto cables = host.snapshotCablesForRetract();
    const auto isLeaving = [&leaving](juce::uint32 uid) {
        return std::any_of(leaving.begin(), leaving.end(), [uid](auto id) { return id.uid == uid; });
    };
    cables.erase(std::remove_if(cables.begin(), cables.end(),
                                [&](const auto& c) { return !isLeaving(c.id.srcUid) && !isLeaving(c.id.dstUid); }),
                 cables.end());
    ghostLeaving(host, leaving, change);
    host.retractCablesGoneSince(cables, /*growAdded=*/false);
}

size_t jackCount(const synth::MacroSet& macros) {
    size_t count = 0;
    for (const auto& macro : macros.getAll())
        count += macro.ports.size();
    return count;
}

} // namespace macro_port_motion
