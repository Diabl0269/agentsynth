// EQHints.h -- the words of the EQ window's help: the hint line for the current selection, and the full key list. Both
// read the live shortcut bindings, so a rebind shows. The components that draw them are EQHintLine and EQKeyList.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

class ShortcutManager;

namespace synth::ui {

/** One part of the hint line: an optional key cap, then its words. */
struct EqHintPart {
    juce::String key;
    juce::String text;
    juce::String spoken() const { return key.isEmpty() ? text : key + " " + text; }
    bool operator==(const EqHintPart& other) const { return key == other.key && text == other.text; }
};

struct EqHint {
    juce::String lead; // the selection it speaks for ("Band 3", "2 bands"); empty when nothing is selected
    std::vector<EqHintPart> parts;
    /** The whole line as read aloud. */
    juce::String spoken() const;
    bool operator==(const EqHint& other) const { return lead == other.lead && parts == other.parts; }
};

/** The hint for `selected` bands (slots), `cursor` the one the keys act on. An action with no key is left out. */
EqHint makeEqHint(const std::vector<int>& selected, int cursor, const ShortcutManager* shortcuts);

/** One line of the key list; `keys` empty when the action is unbound (the row is then left out of the list). */
struct EqKeyRow {
    juce::String action;
    juce::StringArray keys;
};

struct EqKeySection {
    juce::String title;
    std::vector<EqKeyRow> rows;
};

/** Every mouse gesture and key of the EQ curve. */
std::vector<EqKeySection> makeEqKeyList(const ShortcutManager* shortcuts);

} // namespace synth::ui
