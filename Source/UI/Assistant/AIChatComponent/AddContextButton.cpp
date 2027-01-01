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
    setTriggeredByPopupMenuClicks(true);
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
    setTooltip("Add context: the selection, Point" +
               (keys.isEmpty() ? juce::String() : " (" + keys[keys.size() - 1] + ")") +
               ", a track or clip, a preset, a sound, an earlier AI card or the whole project");
}

namespace {
juce::PopupMenu menuOf(const std::vector<AddContextButton::Item>& items) {
    juce::PopupMenu menu;
    for (const auto& item : items) {
        if (item.separator) {
            menu.addSeparator();
            continue;
        }
        if (item.children) {
            menu.addSubMenu(item.label, menuOf(item.children()), item.enabled);
            continue;
        }
        const auto reason = item.unavailable ? item.unavailable() : juce::String();
        juce::PopupMenu::Item entry(reason.isEmpty() ? item.label : item.label + " (" + reason + ")");
        if (item.keyText)
            entry.shortcutKeyDescription = item.keyText();
        entry.action = item.run;
        entry.isEnabled = item.enabled && reason.isEmpty();
        entry.isTicked = item.ticked && item.ticked();
        menu.addItem(std::move(entry));
    }
    return menu;
}
} // namespace

juce::PopupMenu AddContextButton::buildMenu() const { return menuOf(items_); }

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
