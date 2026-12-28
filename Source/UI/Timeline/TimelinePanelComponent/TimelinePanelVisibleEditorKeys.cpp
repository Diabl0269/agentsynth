// The keys of KeyScope::visibleEditor (docs/control/shortcuts-key-scope.md): quantise, the MIDI verbs and the audio
// editor's edits, run on the clip editor that is open from a focus outside it. A key goes only to the editor its action
// names, never to the clip lanes, which answer some of the same ids for their own selection. The drum machine owns
// none.
#include "ClipEditorReach.h"
#include "ShortcutManager/ShortcutManager.h"
#include "ShortcutManager/ShortcutScope.h"
#include "TimelinePanelComponent.h"
#include "UI/Timeline/AudioClipEditor/AudioClipEditorComponent.h"

namespace synth::ui {

namespace {
synth::KeyOwner openEditorOwner(TimelinePanelComponent& panel) {
    if (panel.getPianoRoll().isOpen())
        return synth::KeyOwner::pianoRoll;
    return panel.getAudioClipEditor().isOpen() ? synth::KeyOwner::audioClipEditor : synth::KeyOwner::none;
}
} // namespace

bool openClipEditorTakesKey(TimelinePanelComponent& panel, const ShortcutManager& shortcuts,
                            const juce::KeyPress& key) {
    const auto open = openEditorOwner(panel);
    if (open == synth::KeyOwner::none)
        return false;
    for (const auto& action : synth::visibleEditorActionsForKey(shortcuts, key))
        if (synth::shortcutScopeOf(action)->owner == open)
            return true;
    return false;
}

// The keyboard moves first: a menu the key opens hands focus back to whoever held it, and the audio editor answers
// fewer keys while one of its buttons holds focus.
bool runKeyOnOpenClipEditor(TimelinePanelComponent& panel, const ShortcutManager& shortcuts,
                            const juce::KeyPress& key) {
    if (!openClipEditorTakesKey(panel, shortcuts, key))
        return false;
    auto* editor = openClipEditorGrid(panel);
    if (editor == nullptr || editor->hasKeyboardFocus(true))
        return false;
    focusOpenClipEditor(panel);
    return editor->keyPressed(key);
}

} // namespace synth::ui
