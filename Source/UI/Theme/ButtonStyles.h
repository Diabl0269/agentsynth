#pragma once

#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

// The shared button styles; when to use which: docs/layout/theming.md#buttons.
namespace synth::theme {

constexpr float kChipFontHeight = 12.0f; ///< The text size of a chip.
constexpr int kChipPad = 12;             ///< The padding at each side of a chip's text.

/** Transparent fill with a 1 px theme border, for the second action; call again after a theme change. */
void applyOutlinedStyle(juce::TextButton& button, const Colors& colours);

/** The chip style (a follow-up suggestion, the reply quote): a filled pill, the accent while lit (toggled on). Its
 *  border reaches 3:1 against bg0 and against every colour in `extraBackgrounds` (what the button sits on, such as
 *  `colours.surface`; a translucent one is taken as drawn over bg0). Sets the text size too; call again after a theme
 *  change. */
void applyChipStyle(juce::TextButton& button, const Colors& colours,
                    const std::vector<juce::Colour>& extraBackgrounds = {});

} // namespace synth::theme
