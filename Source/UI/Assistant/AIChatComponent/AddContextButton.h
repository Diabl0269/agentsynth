#pragma once

#include "UI/Layout/IconButton.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth {

/**
 * The + at the left end of the AI request field: "Add context". A press (or Space or Return with the keys on it) opens
 * a small menu of the ways to put part of the project with the next message: the selection, Point at something, a track
 * or clip, a preset, a sound, an earlier AI card or the whole project. The menu is built from a list of items, each
 * with the key it is bound to, so a rebound key shows at once; an item with `children` opens a submenu built as the
 * menu opens.
 */
class AddContextButton : public synth::ui::IconButton {
public:
    static constexpr int kSize = 28;

    /** One way to add context: the words, the key shown beside them (read when the menu opens) and what picking runs.
     *  `children` (when set) makes it a submenu, listed when the menu opens; `enabled` false greys the line (an empty
     *  submenu's one line says why); `separator` draws a rule instead of a line. */
    struct Item {
        juce::String label;
        std::function<juce::String()> keyText;
        std::function<void()> run;
        std::function<std::vector<Item>()> children;
        bool enabled = true;
        bool separator = false;
        /** Read when the menu opens, in this order: why the line cannot be picked now (greyed, with the reason after
         *  its words, since a menu line has no tooltip; empty: it can), then whether it carries a tick. */
        std::function<juce::String()> unavailable = {};
        std::function<bool()> ticked = {};
    };

    AddContextButton();

    /** Replaces the menu's items, in the order they show. */
    void setItems(std::vector<Item> items);
    /** The tooltip names the Point key: "Add context: the selection, Point (Opt+Cmd+P), a track or clip, ...". */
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
