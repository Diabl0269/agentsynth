#pragma once

#include "UI/Layout/IconButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

/**
 * The + at the left end of the AI request field: "Add context". A press (or Space or Return with the keys on it) opens
 * a small menu of the ways to put part of the project with the next message: the selection, or Point at something. The
 * menu is built from a list of items, each with the key it is bound to, so a rebound key shows at once.
 */
class AddContextButton : public synth::ui::IconButton {
public:
    static constexpr int kSize = 28;

    /** One way to add context: the words, the key shown beside them (read when the menu opens) and what picking runs.
     */
    struct Item {
        juce::String label;
        std::function<juce::String()> keyText;
        std::function<void()> run;
    };

    AddContextButton();

    /** Replaces the menu's items, in the order they show. */
    void setItems(std::vector<Item> items);
    /** The tooltip names every item's key: "Add context: the selection or Point (Opt+Cmd+P)". */
    void refreshTooltip();
    /** The menu as a press would show it now; the items' actions are the picks. */
    juce::PopupMenu buildMenu() const;
    /** Opens the menu under the button. */
    void showMenu();
    /** True while the menu is open. */
    bool isMenuOpen() const noexcept { return menuOpen_; }

private:
    std::vector<Item> items_;
    bool menuOpen_ = false;
};

} // namespace synth
