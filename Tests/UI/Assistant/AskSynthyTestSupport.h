#pragma once

// Shared by the "Ask Synthy about this" tests: a guard that wires the menu's handler to a recorder for one test, and
// a finder for the item in a built menu.

#include "UI/Assistant/AskSynthyMenu.h"
#include <gtest/gtest.h>
#include <optional>
#include <vector>

namespace asktest {

inline constexpr const char* kItemText = "Ask Synthy about this";

/** Wires the handler to a list of what was asked, and restores "no handler" when the test ends. */
struct HandlerGuard {
    explicit HandlerGuard(const juce::String& keyText = "Opt+Cmd+A") {
        synth::ui::asksynthy::setHandler(
            [this](const synth::ui::asksynthy::Request& request) { asks.push_back(request); });
        synth::ui::asksynthy::setKeyTextProvider([keyText] { return keyText; });
    }
    ~HandlerGuard() {
        synth::ui::asksynthy::setHandler(nullptr);
        synth::ui::asksynthy::setKeyTextProvider(nullptr);
    }
    HandlerGuard(const HandlerGuard&) = delete;
    HandlerGuard& operator=(const HandlerGuard&) = delete;

    std::vector<synth::ui::asksynthy::Request> asks;
};

/** The item named "Ask Synthy about this" in `menu` (submenus included), or none. */
inline std::optional<juce::PopupMenu::Item> findAskItem(const juce::PopupMenu& menu) {
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next())
        if (it.getItem().text == kItemText) {
            // A real click or Return reaches only an enabled item whose id is not 0 (JUCE's canBeTriggered); a test
            // that runs the action directly would pass on an item nobody can pick.
            EXPECT_TRUE(it.getItem().isEnabled && it.getItem().itemID != 0) << "the item cannot be picked";
            return it.getItem();
        }
    return std::nullopt;
}

} // namespace asktest
