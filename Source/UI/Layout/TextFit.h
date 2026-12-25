#pragma once

#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** True when `text` in `font` is wider than `width` pixels, so a single line of it is drawn cut off. */
inline bool textIsCut(const juce::Font& font, const juce::String& text, int width) {
    return juce::GlyphArrangement::getStringWidthInt(font, text) > width;
}

/** The height of `text` word-wrapped at `width`, never less than one line. Measured as drawFittedText() wraps and
 *  rounded up with 2 px of slack, so a box that lands exactly on a line boundary is not one line short. */
inline int wrappedTextHeight(const juce::Font& font, const juce::String& text, int width) {
    const int line = (int)std::ceil(font.getHeight());
    if (text.isEmpty())
        return line;
    juce::GlyphArrangement ga;
    ga.addJustifiedText(font, text, 0.0f, 0.0f, (float)juce::jmax(20, width), juce::Justification::left);
    return juce::jmax(line, (int)std::ceil(ga.getBoundingBox(0, -1, true).getHeight())) + 2;
}

} // namespace synth::ui
