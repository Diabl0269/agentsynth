#include "ButtonStyles.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/ReadableText.h"

namespace synth::theme {

void applyOutlinedStyle(juce::TextButton& button, const Colors& colours) {
    button.setColour(juce::TextButton::buttonColourId, juce::Colours::transparentBlack);
    button.setColour(juce::TextButton::textColourOffId, colours.textPrimary);
    button.setColour(juce::TextButton::textColourOnId, colours.textPrimary);
    // The 1 px edge is the look-and-feel's own (controlEdge); a transparent fill leaves just the outline.
}

void applyChipStyle(juce::TextButton& button, const Colors& c, const std::vector<juce::Colour>& extraBackgrounds) {
    button.getProperties().set(AppLookAndFeel::kTextFontHeightProperty, kChipFontHeight);
    applyOutlinedStyle(button, c);
    // A chip is filled like the song card's pills, so it reads as a button on the chat's background.
    button.setColour(juce::TextButton::buttonColourId, c.surfaceHi);
    button.setColour(juce::ComboBox::outlineColourId, controlEdge(c, c.surfaceHi, extraBackgrounds));
    button.setColour(juce::TextButton::buttonOnColourId, c.accent);
    button.setColour(juce::TextButton::textColourOnId, readableTextOn(c.accent, c.textPrimary));
}

} // namespace synth::theme
