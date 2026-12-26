#pragma once

#include "UI/Layout/ButtonStateEase.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <juce_gui_basics/juce_gui_basics.h>

// Concern: the look of a card's row of exclusive choices (Length, Detail, Place), drawn the same by each of them.
namespace synth::segments {

inline constexpr int kRowHeight = 24;
inline constexpr int kSegmentGap = 2;
inline constexpr int kLabelWidth = 52; // the row's name at its left
inline constexpr float kCorner = 6.0f;
inline constexpr float kFontSize = 12.0f;

inline juce::Font font(bool chosen) { return juce::Font(kFontSize, chosen ? juce::Font::bold : juce::Font::plain); }

/** The fill under a segment: raised, lighter by `hover` (0..1). */
inline void paintBase(juce::Graphics& g, juce::Rectangle<float> area, const synth::theme::Colors& c, float hover) {
    g.setColour(synth::ui::ButtonStateEase::mix(c.surfaceHi, c.surfaceHi.brighter(0.1f), hover));
    g.fillRoundedRectangle(area, kCorner);
}

/** The accent fill of the chosen segment. */
inline void paintChosen(juce::Graphics& g, juce::Rectangle<float> area, const synth::theme::Colors& c, float amount) {
    g.setColour(c.accent.withMultipliedAlpha(amount));
    g.fillRoundedRectangle(area, kCorner);
}

/** A segment's word, `chosen` (0..1) of the way from plain to the bold ink that reads on the accent. */
inline void paintWord(juce::Graphics& g, juce::Rectangle<int> area, const juce::String& word,
                      const synth::theme::Colors& c, float chosen, float alpha = 1.0f) {
    if (chosen < 1.0f) {
        g.setFont(font(false));
        g.setColour(c.textPrimary.withMultipliedAlpha((1.0f - chosen) * alpha));
        g.drawText(word, area, juce::Justification::centred, true);
    }
    if (chosen > 0.0f) {
        g.setFont(font(true));
        g.setColour(c.iconInk.withMultipliedAlpha(chosen * alpha));
        g.drawText(word, area, juce::Justification::centred, true);
    }
}

} // namespace synth::segments
