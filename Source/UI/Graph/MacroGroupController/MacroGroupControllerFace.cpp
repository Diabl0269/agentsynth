// MacroGroupControllerFace.cpp
//
// Writing a macro's face (docs/macros/custom-module-design.md): one undo step per write, through the same
// graph+macro transaction every other macro edit uses.

#include "AppUndoManager.h"
#include "MacroFace.h"
#include "MacroGroupController.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

void MacroGroupController::setMacroFace(const juce::String& macroId, synth::MacroFaceRef face, bool recordUndo) {
    auto* macro = host_.getMacros().find(macroId);
    if (macro == nullptr || macro->face == face)
        return;

    // A face that makes the folded card bigger pushes its neighbours aside, and one that makes it smaller gives room
    // back, inside the same undo record (the card is sized by its face in syncMacroCards, which the write runs first).
    auto doSetFace = [this, macroId, face] {
        const auto* card = getMacroCard(macroId);
        auto before = card != nullptr && card->isVisible() ? card->getBounds() : juce::Rectangle<int>();
        if (auto* m = host_.getMacros().find(macroId); m != nullptr && m->previewFace) {
            if (const auto from = previewFrom_.find(macroId); from != previewFrom_.end())
                before = from->second;
            m->previewFace.reset();
        }
        CardGlideAnimator::Scope glide(host_.cardGlide());
        host_.getMacros().setFace(macroId, face);
        host_.syncMacroCards();
        const auto* after = getMacroCard(macroId);
        const auto* m = host_.getMacros().find(macroId);
        if (m == nullptr || !m->collapsed || after == nullptr || !after->isVisible() || before.isEmpty())
            return;
        settleFaceRoom(macroId, before);
    };
    if (recordUndo && host_.undo())
        host_.undo()->recordGraphAndMacroChange(host_.graph(), host_.getMacros(), doSetFace);
    else
        doSetFace();

    host_.syncMacroCards();
    host_.requestRepaint();
}

void MacroGroupController::previewMacroFace(const juce::String& macroId, synth::MacroFaceRef face) {
    auto* macro = host_.getMacros().find(macroId);
    if (macro == nullptr || macro->previewFace == face || (face && macro->face))
        return;
    if (face && !macro->previewFace)
        if (const auto* card = getMacroCard(macroId); card != nullptr && card->isVisible())
            previewFrom_[macroId] = card->getBounds();
    macro->previewFace = std::move(face);
    host_.syncMacroCards();
    host_.requestRepaint();
}

std::optional<juce::Rectangle<int>> MacroGroupController::facePreviewedFrom(const juce::String& macroId) const {
    const auto* macro = host_.getMacros().find(macroId);
    const auto from = previewFrom_.find(macroId);
    if (macro == nullptr || !macro->previewFace || from == previewFrom_.end())
        return std::nullopt;
    return from->second;
}

std::vector<std::set<juce::String>>
MacroGroupController::macroPreviewUuids(const std::vector<MacroMemberPreview>& previews) const {
    std::vector<std::set<juce::String>> out;
    for (const auto& p : previews) {
        if (p.isMacro())
            out.push_back(host_.getMacros().descendantMembers(p.macroId));
        else
            out.push_back({nodeUuidFor(juce::AudioProcessorGraph::NodeID(p.nodeUid))});
    }
    return out;
}

// A face's widgets hold attachments into its members' parameters, so a member freed by a path that is not a
// membership change (a mixer insert row, for one) must take the face body down first.
void MacroGroupController::dropFacesBoundTo(const std::vector<juce::AudioProcessorGraph::NodeID>& doomed) {
    for (auto* card : host_.macroCards())
        if (card != nullptr && card->faceBoundTo(doomed))
            card->dropFaceBody();
}
