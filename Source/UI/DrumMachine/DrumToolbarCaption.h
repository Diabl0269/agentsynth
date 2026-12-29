#pragma once

#include "UI/Theme/Theme.h"
#include <juce_gui_basics/juce_gui_basics.h>

// The muted words before a drum machine toolbar field, shared by the timeline's header and the card's rows.
namespace synth::ui::drumtoolbar {

/** The captions' font; their rects are measured with it so no caption touches its field at any type size. */
inline juce::Font captionFont(const synth::theme::Theme& theme) {
    return juce::Font(juce::Font::getDefaultMonospacedFontName(), theme.type.value + 1.0f, juce::Font::plain);
}

/** A caption's room: its words, then the caption gap up to the control (a focus ring paints inside a control's bounds,
 *  so its bounds edge is its visible edge). */
inline int captionWidth(const synth::theme::Theme& theme, const juce::String& text) {
    return juce::GlyphArrangement::getStringWidthInt(captionFont(theme), text) + theme.metrics.captionGap;
}

/** Draws `text` right-justified in `area`, one caption gap short of the control after it. */
inline void paintCaption(juce::Graphics& g, const synth::theme::Theme& theme, const juce::String& text,
                         juce::Rectangle<int> area) {
    g.setFont(captionFont(theme));
    g.setColour(theme.colors.textMuted);
    g.drawText(text, area.withTrimmedRight(theme.metrics.captionGap), juce::Justification::centredRight, true);
}

} // namespace synth::ui::drumtoolbar
