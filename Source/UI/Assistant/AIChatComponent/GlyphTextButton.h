#pragma once

#include "UI/Theme/IconGlyphs.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth {

/** A juce::TextButton that can draw one of the app's line glyphs before its text; without a glyph it is a plain
 *  TextButton. Fill, border and focus ring stay the look and feel's. */
class GlyphTextButton : public juce::TextButton {
public:
    static constexpr int kGlyphSide = 14;
    static constexpr int kGlyphGap = 5;

    void setGlyph(std::optional<synth::theme::Glyph> glyph) {
        glyph_ = glyph;
        repaint();
    }
    std::optional<synth::theme::Glyph> getGlyph() const noexcept { return glyph_; }

    /** The extra width the glyph needs beside the text. */
    int glyphWidth() const noexcept { return glyph_ ? kGlyphSide + kGlyphGap : 0; }
    /** Text, glyph and 12 px at each side. */
    int fitWidth() const {
        const juce::Font font(juce::FontOptions(13.0f));
        return juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, getButtonText())) + glyphWidth() + 24;
    }

    void paintButton(juce::Graphics& g, bool highlighted, bool down) override {
        if (!glyph_) {
            juce::TextButton::paintButton(g, highlighted, down);
            return;
        }
        getLookAndFeel().drawButtonBackground(g, *this, findColour(juce::TextButton::buttonColourId), highlighted,
                                              down);
        const juce::Font font(juce::FontOptions(13.0f));
        const auto colour =
            findColour(juce::TextButton::textColourOffId).withMultipliedAlpha(isEnabled() ? 1.0f : 0.5f);
        const int textWidth = juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, getButtonText()));
        const int total = juce::jmin(getWidth() - 8, glyphWidth() + textWidth);
        auto row = getLocalBounds().withSizeKeepingCentre(total, getHeight());
        synth::theme::paintGlyph(g, *glyph_, row.removeFromLeft(kGlyphSide).toFloat(), colour);
        row.removeFromLeft(kGlyphGap);
        g.setColour(colour);
        g.setFont(font);
        g.drawFittedText(getButtonText(), row, juce::Justification::centredLeft, 1);
    }

private:
    std::optional<synth::theme::Glyph> glyph_;
};

} // namespace synth
