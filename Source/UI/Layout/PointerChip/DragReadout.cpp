// Concern: the box, font and ShownFade numbers every drag readout shares (see DragReadout.h).
#include "DragReadout.h"

#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui::drag_readout {

namespace {
constexpr float kBoxPadX = 14.0f;
constexpr float kBoxPadY = 8.0f;

juce::Font font(const synth::theme::Theme& theme) { return juce::Font(juce::FontOptions(theme.type.label + 1.0f)); }
} // namespace

// The popups' numbers.
void fadeTo(ShownFade& fade, bool shown) {
    if (shown)
        fade.fadeTo(1.0f, kFadeInMs, easeOutCubic);
    else
        fade.fadeTo(0.0f, kFadeOutMs, easeInCubic);
}

juce::Point<int> boxSize(const synth::theme::Theme& theme, const juce::String& text) {
    const auto f = font(theme);
    return {(int)std::ceil(std::ceil(juce::GlyphArrangement::getStringWidth(f, text)) + kBoxPadX),
            (int)std::ceil(std::ceil(f.getHeight()) + kBoxPadY)};
}

void paint(juce::Graphics& g, const synth::theme::Theme& theme, juce::Rectangle<float> box, const juce::String& text,
           float alpha) {
    synth::theme::paintTooltipBox(g, box, theme, alpha);
    g.setColour(theme.colors.textPrimary.withMultipliedAlpha(alpha));
    g.setFont(font(theme));
    g.drawText(text, box, juce::Justification::centred, false);
}

} // namespace synth::ui::drag_readout
