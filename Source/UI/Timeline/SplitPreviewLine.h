#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// The line that shows where the Split tool will cut, drawn the same in the clip lanes and the audio clip editor.
namespace synth::ui::splitpreview {

// The repaint strip reaches this far either side of the 1 px stroke.
constexpr int kMarginPx = 2;

inline juce::Rectangle<int> strip(int x, int y, int height) { return {x - kMarginPx, y, 2 * kMarginPx + 1, height}; }

inline void paint(juce::Graphics& g, juce::Rectangle<int> bounds, juce::Colour accent) {
    const float x = (float)bounds.getCentreX();
    g.setColour(accent.withAlpha(0.9f));
    g.drawLine(x, (float)bounds.getY(), x, (float)bounds.getBottom(), 1.0f);
}

} // namespace synth::ui::splitpreview
