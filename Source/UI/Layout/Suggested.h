#pragma once

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

// Suggested.h (docs/layout/theming.md#suggested-controls): the look of a control the app suggests using next. A chip
// takes an accent tint through ChipState::suggested, its text the ink below and its corner the dot; a menu row takes
// the dot and a count. The dot is there so the state never rests on colour alone. Message thread only.
namespace synth::ui {

inline constexpr float kSuggestedDotSize = 6.0f;

/** The text colour, readable on `fill`, of a chip painted with ChipState::suggested, `amount` of the way from `plain`.
 */
juce::Colour suggestedInk(const synth::theme::Theme& theme, juce::Colour fill, juce::Colour plain, float amount);

/** The dot at the top right corner of `chip`, ringed in the surface behind it. `on` is a chip that is also switched on
 *  (its fill is the accent already, so the dot takes `ink`). */
void paintSuggestedDot(juce::Graphics& g, juce::Rectangle<float> chip, const synth::theme::Theme& theme, float amount,
                       bool on, juce::Colour ink);

struct SuggestedRow {
    juce::String text;
    bool enabled = true;
    int count = 0; // above 0: a dot and this number, "this row would help"
    bool ticked = false;
    bool suggested = false;        // the dot alone, for a row with nothing to count
    std::function<void(bool)> hot; // the row gained or lost the menu's highlight, by pointer or key
};

/** A menu row that looks like its native neighbours and can carry the dot and count. */
void addSuggestedMenuRow(juce::PopupMenu& menu, int itemId, SuggestedRow row, std::function<void()> action = {});

} // namespace synth::ui
