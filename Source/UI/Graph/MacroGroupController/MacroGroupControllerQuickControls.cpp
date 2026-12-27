// MacroGroupControllerQuickControls.cpp
//
// Knobs the assistant puts on the card of a sound that is already on the canvas (docs/ai/quick-controls.md): the
// sound's macro, or a new one around its modules, folded with the wanted front. Runs inside the caller's one undo
// record and restore bracket, which is what flies the modules into the card, so nothing here starts a fold itself.

#include "MacroFace.h"
#include "MacroGroupController.h"

#include "AI/AIStateMapper/GraphRebuildBatch.h"

#include <algorithm>

bool MacroGroupController::applyQuickControls(const juce::String& macroId, const juce::String& name,
                                              const std::vector<juce::String>& memberUuids,
                                              const synth::MacroFace& face) {
    const synth::GraphRebuildScope rebuildScope{host_.graph()};
    if (macroId.isEmpty()) {
        std::vector<juce::AudioProcessorGraph::NodeID> ids;
        for (auto* node : host_.graph().getNodes())
            if (std::find(memberUuids.begin(), memberUuids.end(), node->properties["uuid"].toString()) !=
                memberUuids.end())
                ids.push_back(node->nodeID);
        // Ports for every crossing cable whatever the grouping preference says: the folded card is all that is left of
        // the sound on the canvas, so its cables must end on it.
        return ids.size() == memberUuids.size() &&
               groupNodes(ids, name, synth::MacroFaceRef(face), /*autoCreatePorts=*/true).isNotEmpty();
    }

    const auto* existing = host_.getMacros().find(macroId);
    if (existing == nullptr)
        return false;
    auto next = face;
    if (existing->face.has_value())
        next.header = existing->face->header; // new controls, the same look
    setMacroFace(macroId, synth::MacroFaceRef(next), /*recordUndo=*/false);
    if (const auto* macro = host_.getMacros().find(macroId); macro != nullptr && !macro->collapsed) {
        batchingFolds_ = true; // the caller's bracket folds it, from the picture it took before
        applyMacroCollapsed(macroId, true);
        batchingFolds_ = false;
        returnDeferredNeighbours();
    }
    return true;
}
