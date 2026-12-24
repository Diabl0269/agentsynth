#pragma once

#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The height of `text` wrapped to `width`, as the chat's bubbles, cards and in-place editors measure it, so they all
// wrap alike. The 2 px of slack covers a line boundary that rounds the other way when the editor lays it out.
inline int wrappedTextHeight(const juce::Font& font, const juce::String& text, int width) {
    if (text.isEmpty())
        return (int)std::ceil(font.getHeight());
    juce::GlyphArrangement ga;
    ga.addJustifiedText(font, text, 0.0f, 0.0f, (float)juce::jmax(20, width), juce::Justification::left);
    return juce::jmax((int)std::ceil(font.getHeight()), (int)std::ceil(ga.getBoundingBox(0, -1, true).getHeight())) + 2;
}

} // namespace synth
