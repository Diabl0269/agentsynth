// MacroFaceEditor.cpp -- builds the face source and hands the on-card editor to its owner.

#include "MacroFaceEditor.h"
#include "CardLayoutOnCardEditor.h"
#include "MacroFaceLayoutSource.h"
#include "OnCardEditorOwner.h"
#include "UI/Graph/CanvasCardKeyboard/CanvasCardKeyboard.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"

namespace synth::ui {

bool openMacroFaceEditor(GraphEditor& graph, const juce::String& macroId) {
    closeOnCardLayoutEditor(graph);
    auto* card = graph.getMacroController().getMacroCard(macroId);
    const auto* macro = graph.getMacros().find(macroId);
    if (card == nullptr || !card->isVisible() || macro == nullptr || !macro->collapsed)
        return false;
    auto* undo = graph.getUndoManager();
    auto source = std::make_unique<MacroFaceLayoutSource>(graph, undo, macroId);
    source->showOpeningFace();
    card->toFront(false); // the editor's preview may cover a neighbour until something is written
    auto editor =
        CardLayoutOnCardEditor::openOver(graph, undo, std::move(source), graph.getCardKeyboard().getShortcutManager());
    if (editor == nullptr) {
        graph.getMacroController().previewMacroFace(macroId, std::nullopt);
        return false;
    }
    adoptOnCardLayoutEditor(graph, std::move(editor));
    return true;
}

} // namespace synth::ui
