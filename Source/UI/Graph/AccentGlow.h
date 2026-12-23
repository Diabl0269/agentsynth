#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// AccentGlow.h: the accent glow that says "this is where it goes": a 2 px accent line over a soft 4 px accent wash.
// Shared by a folded macro card's cable-drop hint and the mark a Drum Kit pad puts on its instrument, so the two read
// the same.
namespace synth::ui {

/** `line` is the middle of the 2 px line. The wash's middle lies `washInset` inside it; negative puts it outside, so
 *  the glow spreads out from a card instead of into it. */
inline void paintAccentGlow(juce::Graphics& g, juce::Rectangle<float> line, float cornerRadius, juce::Colour accent,
                            float washInset, float alpha = 1.0f) {
    g.setColour(accent.withMultipliedAlpha(0.25f * alpha));
    g.drawRoundedRectangle(line.reduced(washInset), cornerRadius + juce::jmax(0.0f, -washInset), 4.0f);
    g.setColour(accent.withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(line, cornerRadius, 2.0f);
}

} // namespace synth::ui
