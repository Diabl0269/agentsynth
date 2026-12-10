// CardLayoutDropChip.cpp -- the pill that names the slot a drag would fill.
#include "CardLayoutDropChip.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr float kChipPadding = 14.0f;

juce::Font chipFont(const synth::theme::Theme& theme) {
    return juce::Font(juce::FontOptions(theme.type.label, juce::Font::bold));
}

} // namespace

CardLayoutDropChip::CardLayoutDropChip() {
    setComponentID("layoutDropChip");
    setAccessible(false);
    setInterceptsMouseClicks(false, false);
}

void CardLayoutDropChip::setText(const juce::String& text) {
    if (text == text_)
        return;
    text_ = text;
    repaint();
}

int CardLayoutDropChip::preferredWidth() const {
    const auto font = chipFont(synth::theme::themeOf(*this));
    return (int)std::ceil(juce::GlyphArrangement::getStringWidth(font, text_) + kChipPadding);
}

void CardLayoutDropChip::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.accent);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), (float)getHeight() * 0.5f);
    g.setColour(theme.colors.bg0);
    g.setFont(chipFont(theme));
    g.drawText(text_, getLocalBounds(), juce::Justification::centred);
}

// Test mode reads the words, so a scenario can check the chip names the place with no number.
void CardLayoutDropChip::addTestModeState(juce::DynamicObject& into) const { into.setProperty("text", text_); }

} // namespace synth::ui
