// EQKeyCap.h -- the small boxed key the EQ window's hint line and key list both draw.
#pragma once

#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

inline constexpr float kEqKeyCapPt = 10.5f;
inline constexpr int kEqKeyCapHeight = 16;

inline int eqKeyCapWidth(const juce::String& key) {
    return juce::jmax(18, juce::roundToInt(juce::GlyphArrangement::getStringWidth(juce::Font(kEqKeyCapPt), key)) + 10);
}

/** Paints `key` as a cap centred vertically in `area` (as wide as eqKeyCapWidth). */
inline void paintEqKeyCap(juce::Graphics& g, juce::Rectangle<float> area, const juce::String& key,
                          const synth::theme::Colors& colors) {
    const auto box = area.withSizeKeepingCentre(area.getWidth(), (float)kEqKeyCapHeight);
    g.setColour(colors.surfaceHi);
    g.fillRoundedRectangle(box, 4.0f);
    g.setColour(colors.border);
    g.drawRoundedRectangle(box.reduced(0.5f), 4.0f, 1.0f);
    g.setColour(colors.textPrimary);
    g.setFont(juce::Font(kEqKeyCapPt));
    g.drawText(key, box.toNearestInt(), juce::Justification::centred, false);
}

} // namespace synth::ui
