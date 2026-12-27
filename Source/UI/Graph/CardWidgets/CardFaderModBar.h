#pragma once

// The modulation bar a card fader draws, on its own so that painting one does not mean including the fader.

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** Paints a fader's modulation bar: `bar` in `colour`, brighter and wider while `hovered`. */
void paintCardFaderModBar(juce::Graphics& g, juce::Rectangle<float> bar, juce::Colour colour, bool hovered);

} // namespace synth::ui
