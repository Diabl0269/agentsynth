// MacroGroupControllerFace.cpp
//
// Writing a macro's face (docs/macros/custom-module-design.md): one undo step per write, through the same
// graph+macro transaction every other macro edit uses.

#include "AppUndoManager.h"
#include "MacroFace.h"
#include "MacroGroupController.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

void MacroGroupController::setMacroFace(const juce::String& macroId, synth::MacroFaceRef face) {
    auto* macro = host_.getMacros().find(macroId);
    if (macro == nullptr || macro->face == face)
        return;

    // A face that makes the folded card bigger pushes its neighbours aside inside the same undo record (the card is
    // sized by its face in syncMacroCards, which the write runs first).
    auto doSetFace = [this, macroId, face] {
        const auto* card = getMacroCard(macroId);
        const auto before = card != nullptr && card->isVisible() ? card->getBounds() : juce::Rectangle<int>();
        host_.getMacros().setFace(macroId, face);
        host_.syncMacroCards();
        const auto* after = getMacroCard(macroId);
        const auto* m = host_.getMacros().find(macroId);
        if (m != nullptr && m->collapsed && after != nullptr && after->isVisible() &&
            (after->getWidth() > before.getWidth() || after->getHeight() > before.getHeight()))
            makeRoomFor("m:" + macroId, before);
    };
    if (host_.undo())
        host_.undo()->recordGraphAndMacroChange(host_.graph(), host_.getMacros(), doSetFace);
    else
        doSetFace();

    host_.syncMacroCards();
    host_.requestRepaint();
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
