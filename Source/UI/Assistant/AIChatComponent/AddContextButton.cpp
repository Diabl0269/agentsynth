#include "AddContextButton.h"
#include "TestMode/TestModeStateProvider.h"

namespace synth {

// Concern: the + button's look-in-place and the menu it opens. What each pick does is the chat's.

AddContextButton::AddContextButton()
    : synth::ui::IconButton("Add context", synth::theme::Glyph::Plus) {
    setComponentID("aiAddContext");
    setTitle("Add context");
    setWantsKeyboardFocus(true);
    setClickingTogglesState(false);
    onClick = [this] { showMenu(); };
    synth::testmode::setStateProvider(*this, [this](juce::DynamicObject& into) {
        juce::StringArray labels;
        for (const auto& item : items_)
            labels.add(item.label);
        into.setProperty("menuItems", labels.joinIntoString(" | "));
        into.setProperty("menuOpen", menuOpen_);
    });
}

void AddContextButton::setItems(std::vector<Item> items) {
    items_ = std::move(items);
    refreshTooltip();
}

void AddContextButton::refreshTooltip() {
    juce::StringArray keys;
    for (const auto& item : items_)
        if (const auto key = item.keyText ? item.keyText() : juce::String(); key.isNotEmpty())
            keys.add(key);
    setTooltip("Add context: the selection or Point" +
               (keys.isEmpty() ? juce::String() : " (" + keys[keys.size() - 1] + ")"));
}

juce::PopupMenu AddContextButton::buildMenu() const {
    juce::PopupMenu menu;
    for (const auto& item : items_) {
        juce::PopupMenu::Item entry(item.label);
        if (item.keyText)
            entry.shortcutKeyDescription = item.keyText();
        entry.action = item.run;
        menu.addItem(std::move(entry));
    }
    return menu;
}

void AddContextButton::showMenu() {
    if (items_.empty() || menuOpen_)
        return;
    menuOpen_ = true;
    juce::Component::SafePointer<AddContextButton> safe(this);
    buildMenu().showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this), [safe](int) {
        if (safe != nullptr)
            safe->menuOpen_ = false;
    });
}

} // namespace synth
