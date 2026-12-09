#pragma once

#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>

// DragReadout.h -- the look and the fade of a value readout that is up while something is dragged (the morph map's
// "Morph X 0.42", the Draw pen's "5 cycles"): the shared tooltip box, centred label text, 160 ms in and 110 ms out on
// a ShownFade. Every such readout draws through here, so they cannot drift apart.
namespace synth::theme {
struct Theme;
}

namespace synth::ui::drag_readout {

constexpr double kFadeInMs = 160.0;
constexpr double kFadeOutMs = 110.0;

/** Starts `fade` towards shown or hidden with the readout's own durations and easings. */
void fadeTo(ShownFade& fade, bool shown);
/** The whole-pixel size of the box that holds `text`. */
juce::Point<int> boxSize(const synth::theme::Theme& theme, const juce::String& text);
/** Draws the box and its text at `alpha`. */
void paint(juce::Graphics& g, const synth::theme::Theme& theme, juce::Rectangle<float> box, const juce::String& text,
           float alpha);

} // namespace synth::ui::drag_readout
