// MacroGroupControllerCustomModule.cpp
//
// The assistant's custom module (docs/ai/patch-format.md#the-module-request): the modules an edit plan just created
// grouped into one folded macro wearing the face the plan asked for, with ports for every cable that crosses its
// border. Runs inside the plan's one undo record, while the canvas has no cards.

#include "MacroFace.h"
#include "MacroGroupController.h"

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/AIStateMapper/GraphRebuildBatch.h"

#include <limits>

namespace {

// The top-left of the members' stored spots (placeNewModules has just given each one): the folded card stands where
// its modules were, as a grouped selection's does. Read from the model, since the canvas holds no cards here.
juce::Point<int> membersOrigin(juce::AudioProcessorGraph& graph, const std::vector<juce::String>& memberUuids) {
    int left = std::numeric_limits<int>::max(), top = std::numeric_limits<int>::max();
    for (auto* node : graph.getNodes()) {
        const auto uuid = node->properties["uuid"].toString();
        if (std::find(memberUuids.begin(), memberUuids.end(), uuid) == memberUuids.end())
            continue;
        const int x = node->properties.getWithDefault("x", -1);
        const int y = node->properties.getWithDefault("y", -1);
        if (x == -1 || y == -1)
            continue;
        left = std::min(left, x);
        top = std::min(top, y);
    }
    if (left == std::numeric_limits<int>::max())
        return {};
    return {left, top};
}

} // namespace

// The grouping a selection gets (one collapsed macro in the members' shared container, crossing cables spliced
// through auto ports), without the selection, the cards or an undo record: the caller's batch holds the step.
juce::String MacroGroupController::addCustomModule(const juce::String& name,
                                                   const std::vector<juce::String>& memberUuids,
                                                   const synth::MacroFace& face) {
    auto& graph = host_.graph();
    const synth::GraphRebuildScope rebuildScope{graph};
    const auto portPlan = buildMacroPortCrossingPlan(memberUuids);
    const auto id = addMacroForMembers(memberUuids, name, membersOrigin(graph, memberUuids));
    if (id.isEmpty())
        return {};
    host_.getMacros().setFace(id, face);
    if (!portPlan.empty())
        spliceMacroPorts(id, portPlan);
    return id;
}
