// CardLayoutNudgeBadge.cpp -- the offset badge of a nudged lane control: an accent pill like the drop chip's, with the
// offset as signed numbers.
#include "CardLayoutNudgeBadge.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {

constexpr float kPadding = 14.0f;

juce::String signed_(int value) { return value > 0 ? "+" + juce::String(value) : juce::String(value); }

} // namespace

CardLayoutNudgeBadge::CardLayoutNudgeBadge() {
    setComponentID("layoutNudgeBadge");
    setAccessible(false);
    setTooltip("Double-click to put the control back at its slot (Shift+Alt+0)");
}

juce::String CardLayoutNudgeBadge::describe(juce::Point<int> nudge) {
    return signed_(nudge.x) + " / " + signed_(nudge.y) + " px";
}

int CardLayoutNudgeBadge::preferredWidth() const {
    const auto& theme = synth::theme::themeOf(*this);
    const auto font = juce::Font(juce::FontOptions(theme.type.label, juce::Font::bold));
    return juce::roundToInt(juce::GlyphArrangement::getStringWidth(font, text_) + kPadding);
}

void CardLayoutNudgeBadge::setNudge(juce::Point<int> nudge) {
    const auto text = describe(nudge);
    if (text == text_)
        return;
    text_ = text;
    setTitle(text);
    repaint();
}

void CardLayoutNudgeBadge::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto area = getLocalBounds().toFloat();
    g.setColour(theme.colors.accent);
    g.fillRoundedRectangle(area, area.getHeight() * 0.5f);
    g.setColour(theme.colors.bg0);
    g.setFont(juce::Font(juce::FontOptions(theme.type.label, juce::Font::bold)));
    g.drawText(text_, getLocalBounds(), juce::Justification::centred);
}

void CardLayoutNudgeBadge::mouseDoubleClick(const juce::MouseEvent&) {
    if (onReset)
        onReset();
}

} // namespace synth::ui
