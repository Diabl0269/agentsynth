// MacroGroupControllerFace.cpp
//
// Writing a macro's face (docs/macros/custom-module-design.md): one undo step per write, through the same
// graph+macro transaction every other macro edit uses.

#include "AppUndoManager.h"
#include "MacroFace.h"
#include "MacroGroupController.h"

void MacroGroupController::setMacroFace(const juce::String& macroId, synth::MacroFaceRef face) {
    auto* macro = host_.getMacros().find(macroId);
    if (macro == nullptr || macro->face == face)
        return;

    auto doSetFace = [this, macroId, face] { host_.getMacros().setFace(macroId, face); };
    if (host_.undo())
        host_.undo()->recordGraphAndMacroChange(host_.graph(), host_.getMacros(), doSetFace);
    else
        doSetFace();

    host_.syncMacroCards();
    host_.requestRepaint();
}
