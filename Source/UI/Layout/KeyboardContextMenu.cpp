#include "UI/Layout/KeyboardContextMenu.h"

#include "ShortcutManager/ShortcutManager.h"

namespace synth::ui {

bool isOpenContextMenuKeyPress(const juce::KeyPress& key, const ShortcutManager& shortcutManager) {
    return shortcutManager.getActionsForKeyPress(key).contains("openContextMenu");
}

// A Down press lights the row. Options::withInitiallySelectedItem finds a row by its id, which a row that opens a
// submenu does not have, and giving it one makes Return on it dismiss the menu with that id.
void showMenuFromKey(juce::PopupMenu& menu, const juce::PopupMenu::Options& options, juce::Rectangle<int> screenArea,
                     std::function<void(int)> onResult) {
    auto* modalBefore = juce::Component::getCurrentlyModalComponent();
    menu.showMenuAsync(options.withTargetScreenArea(screenArea), std::move(onResult));
    if (auto* window = juce::Component::getCurrentlyModalComponent(); window != nullptr && window != modalBefore)
        window->keyPressed(juce::KeyPress(juce::KeyPress::downKey));
}

bool isRecolourKeyPress(const juce::KeyPress& key, const ShortcutManager& shortcutManager) {
    return shortcutManager.getActionsForKeyPress(key).contains("recolourFocusedItem");
}

} // namespace synth::ui
