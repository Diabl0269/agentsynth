#pragma once

// PolarityJackMark.h (docs/layout/polarity-mark.md): an output jack whose source the user set to bipolar shows a
// "+-" sign (the plus-minus glyph) between its name and its dot; the name moves left to make room. The sign fades with
// the controls' marks, so a flip reads in one motion on the knob and on the jack.

#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** The room the sign takes at the label's right end, and so how far the name moves left when it shows. */
inline constexpr int kPolarityJackSignWidth = 11;

/** Where the sign is drawn for the output jack whose dot centre is `centre`. */
juce::Rectangle<int> polarityJackSignBounds(juce::Point<int> centre);

/** The output jack's label bounds with the sign showing `mark` (0..1) of the way. */
juce::Rectangle<int> outputJackLabelBounds(juce::Point<int> centre, float mark);

/** Paints the output jack's name (right-aligned in `labelColour`) and, at `mark`, its sign (in the text colour), both
 *  at `alpha`. */
void paintOutputJackLabel(juce::Graphics& g, const synth::theme::Theme& theme, const juce::String& label,
                          juce::Point<int> centre, juce::Colour labelColour, float alpha, float mark);

/** The plus-minus sign itself. */
juce::String polarityJackSign();

} // namespace synth::ui
