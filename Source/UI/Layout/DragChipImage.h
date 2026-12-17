#pragma once

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** The small chip a drag carries: `name` on the raised surface with an accent outline, drawn at twice the size so it
 *  stays sharp on a high-density screen. `themed` supplies the theme. */
inline juce::ScaledImage makeDragChipImage(const juce::Component& themed, const juce::String& name) {
    constexpr float kFontSize = 13.0f;
    constexpr int kHeight = 26;
    constexpr int kPadding = 12;
    constexpr int kMaxWidth = 240;
    constexpr float kScale = 2.0f;
    const auto& theme = synth::theme::themeOf(themed);
    const juce::Font font{juce::FontOptions(kFontSize)};
    const int width =
        juce::jmin(kMaxWidth, (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, name)) + 2 * kPadding);
    juce::Image image(juce::Image::ARGB, juce::roundToInt((float)width * kScale),
                      juce::roundToInt((float)kHeight * kScale), true);
    juce::Graphics g(image);
    g.addTransform(juce::AffineTransform::scale(kScale));
    const auto chip = juce::Rectangle<float>(0.0f, 0.0f, (float)width, (float)kHeight);
    g.setColour(theme.colors.surfaceHi.withAlpha(0.95f));
    g.fillRoundedRectangle(chip, theme.metrics.cornerRadiusSmall);
    g.setColour(theme.colors.accent);
    g.drawRoundedRectangle(chip.reduced(0.5f), theme.metrics.cornerRadiusSmall, theme.metrics.borderWidth);
    g.setColour(theme.colors.textPrimary);
    g.setFont(font);
    g.drawText(name, chip.reduced((float)kPadding, 0.0f), juce::Justification::centredLeft, true);
    return juce::ScaledImage(image, (double)kScale);
}

} // namespace synth::ui
