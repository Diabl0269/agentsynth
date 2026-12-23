#include "ButtonStyles.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ReadableText.h"

namespace synth::theme {

void applyOutlinedStyle(juce::TextButton& button, const Colors& colours) {
    button.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    button.setColour(juce::TextButton::textColourOffId, colours.textPrimary);
    button.setColour(juce::TextButton::textColourOnId, colours.textPrimary);
    // The 1 px border is the look-and-feel's own (colours.border); a transparent fill leaves just the outline.
}

void applyChipStyle(juce::TextButton& button, const Colors& c, const std::vector<juce::Colour>& extraBackgrounds) {
    constexpr double kBorderContrast = 3.0; // WCAG 1.4.11
    std::vector<juce::Colour> backgrounds{c.bg0};
    for (const auto background : extraBackgrounds)
        backgrounds.push_back(c.bg0.overlaidWith(background)); // the contrast math ignores alpha
    button.getProperties().set(AppLookAndFeel::kTextFontHeightProperty, kChipFontHeight);
    applyOutlinedStyle(button, c);
    // A chip is filled like the song card's pills, so it reads as a button on the chat's background.
    button.setColour(juce::TextButton::buttonColourId, c.surfaceHi);
    button.setColour(juce::ComboBox::outlineColourId, nudgeToContrast(c.border, backgrounds, kBorderContrast));
    button.setColour(juce::TextButton::buttonOnColourId, c.accent);
    button.setColour(juce::TextButton::textColourOnId, readableTextOn(c.accent, c.textPrimary));
}

} // namespace synth::theme
