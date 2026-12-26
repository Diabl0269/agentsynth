#pragma once

#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The look of a selected stretch of time: a wash over it and a line at each edge. The clip lanes' range and the audio
// clip editor's selected part both draw with it.
namespace synth::ui::rangewash {

inline constexpr float kWashAlpha = 0.16f;
inline constexpr float kEdgeAlpha = 0.9f;
inline constexpr float kEdgeWidth = 1.5f;

/** `opacity` fades the whole of it (1 = at rest). */
inline void paint(juce::Graphics& g, juce::Rectangle<float> rect, const synth::theme::Theme& theme,
                  float opacity = 1.0f) {
    g.setColour(theme.colors.textPrimary.withAlpha(kWashAlpha * opacity));
    g.fillRect(rect);
    g.setColour(theme.colors.accent.withAlpha(kEdgeAlpha * opacity));
    g.drawLine(rect.getX(), rect.getY(), rect.getX(), rect.getBottom(), kEdgeWidth);
    g.drawLine(rect.getRight(), rect.getY(), rect.getRight(), rect.getBottom(), kEdgeWidth);
}

} // namespace synth::ui::rangewash
