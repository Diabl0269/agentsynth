// MainComponentSnippetSave.cpp -- "Save as Snippet": ask for the name (and whether the recordings come too), then
// write the selection into the library.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "ShortcutManager/ShortcutManager.h"
#include "SnippetManager.h"
#include "UI/Chrome/SaveSnippetDialog.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/MacroGroupController/MacroGroupController.h"
#include "UI/Layout/PopupMotion.h"

/** Asks for a name and saves the canvas selection as a snippet. No-op (with a status-bar
 *  note) when nothing is selected. */
void MainComponent::promptSaveSnippet() {
    const int selectionCount = graphEditor.getSelectionCount();
    if (selectionCount == 0) {
        statusBar.showMessage("Select one or more modules first (" + platformCommandKeyName() + "+drag on the canvas)");
        return;
    }

    const auto recordings =
        synth::SnippetSounds::findRecordings(graphEditor.extractSelectionSnippet({}), audioEngine.getGraph());
    auto built = std::make_shared<synth::ui::SaveSnippetWindow>(synth::ui::buildSaveSnippetWindow(
        selectionCount, graphEditor.getMacroController().soleSelectedMacroName(), recordings));

    // SafePointer, not a raw `this`: the dialog outlives this call and the window can be closed
    // while it is still open, which would otherwise leave the callback touching a destroyed
    // MainComponent.
    juce::Component::SafePointer<MainComponent> safeThis(this);

    synth::ui::PopupMotion::attach(*built->window);
    built->window->enterModalState(
        true, juce::ModalCallbackFunction::create([safeThis, built](int result) {
            const bool withRecordings = built->wantsRecordings();
            const auto typed = built->window->getTextEditorContents("name");
            // The window goes now; the switch it shows outlives it.
            const std::unique_ptr<juce::AlertWindow> closing(std::move(built->window));
            auto* self = safeThis.getComponent();
            if (result != 1 || self == nullptr)
                return;

            const auto name = synth::SnippetManager::sanitiseName(typed);
            if (name.isEmpty()) {
                self->statusBar.showMessage("Snippet not saved - the name was empty or unusable");
                return;
            }
            auto snippet = self->graphEditor.extractSelectionSnippet(name);
            const auto dir = synth::SnippetManager::getDefaultSnippetsDirectory();
            juce::String error;
            if (synth::SnippetSounds::attach(snippet, self->audioEngine.getGraph(), dir, withRecordings, error) &&
                synth::SnippetManager::saveSnippet(dir, name, snippet)) {
                self->refreshSnippetLibrary();
                self->statusBar.showMessage("Saved snippet \"" + name + "\"");
            } else {
                self->statusBar.showMessage(("Could not save snippet \"" + name + "\". " + error).trim());
            }
        }),
        false);
}
