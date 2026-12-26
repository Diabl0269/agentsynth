// PianoRollComponent -- the right-click menu of a note. The class itself is declared in PianoRollComponent.h; sibling
// PianoRoll<Concern>.cpp units in this directory hold the rest.

#include "PianoRollNoteMenu.h"
#include "PianoRollComponent.h"
#include "UI/Assistant/AskSynthyMenu.h"
#include "UI/Layout/ContextMenuPlacement.h"

namespace synth::ui {

// The note is part of the selection once the item is picked: a note that is one of several selected keeps them all,
// one outside the selection is asked about alone.
juce::PopupMenu PianoRollComponent::buildNoteContextMenu(synth::NoteId id) {
    juce::PopupMenu menu;
    juce::Component::SafePointer<PianoRollComponent> safe(this);
    asksynthy::appendItem(menu, selectionctx::Kind::notes, [safe, id] {
        if (safe == nullptr || safe->selection_.contains(id))
            return;
        safe->selection_.setSelection({id});
        safe->repaint();
    });
    return menu;
}

std::function<void(juce::PopupMenu&)>& pianoroll::noteMenuHookForTest() {
    static std::function<void(juce::PopupMenu&)> hook;
    return hook;
}

void pianoroll::showNoteMenu(PianoRollComponent& roll, synth::NoteId id,
                             const std::optional<juce::Rectangle<int>>& keyboardAnchor) {
    auto menu = roll.buildNoteContextMenu(id);
    if (menu.getNumItems() == 0)
        return; // no AI panel wired: nothing to offer
    if (const auto& hook = noteMenuHookForTest(); hook) {
        hook(menu);
        return;
    }
    menu.showMenuAsync(contextMenuOptions(keyboardAnchor));
}

bool PianoRollComponent::showContextMenuForKeyboardFocus() {
    const auto focused = getFocusedNote();
    if (!focused.isValid())
        return false;
    const auto rect = getNoteRect(focused);
    pianoroll::showNoteMenu(*this, focused, rect.isEmpty() ? getScreenBounds() : localAreaToGlobal(rect));
    return true;
}

} // namespace synth::ui
