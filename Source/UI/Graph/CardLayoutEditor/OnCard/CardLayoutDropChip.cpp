// CardLayoutDropChip.cpp -- the pill that names the slot a drag would fill.
#include "CardLayoutDropChip.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <limits>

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

// Every free place nearest the wanted one lies against an edge of something (or of the area), so only those lines are
// tried: across and down, each taken box's two sides plus the wanted place and the area's own edges.
juce::Rectangle<int> CardLayoutDropChip::clearSpot(juce::Rectangle<int> preferred, juce::Rectangle<int> area,
                                                   const std::vector<juce::Rectangle<int>>& taken) {
    const int maxX = std::max(area.getX(), area.getRight() - preferred.getWidth());
    const int maxY = std::max(area.getY(), area.getBottom() - preferred.getHeight());
    std::vector<int> xs{preferred.getX(), area.getX(), maxX};
    std::vector<int> ys{preferred.getY(), area.getY(), maxY};
    for (const auto& box : taken) {
        xs.insert(xs.end(), {box.getX() - preferred.getWidth() - 1, box.getRight() + 1});
        ys.insert(ys.end(), {box.getY() - preferred.getHeight() - 1, box.getBottom() + 1});
    }
    auto best = preferred.withPosition(juce::jlimit(area.getX(), maxX, preferred.getX()),
                                       juce::jlimit(area.getY(), maxY, preferred.getY()));
    auto bestDistance = std::numeric_limits<long long>::max();
    for (const int y : ys)
        for (const int x : xs) {
            if (x < area.getX() || x > maxX || y < area.getY() || y > maxY)
                continue;
            const long long dx = x - preferred.getX(), dy = y - preferred.getY();
            const auto distance = dx * dx + dy * dy;
            const auto spot = preferred.withPosition(x, y);
            if (distance < bestDistance && std::none_of(
                                               taken.begin(), taken.end(),
                                               [&spot](const auto& box) { return box.expanded(1).intersects(spot); })) {
                best = spot;
                bestDistance = distance;
            }
        }
    return best;
}

void CardLayoutDropChip::paint(juce::Graphics& g) {
    const auto& theme = synth::theme::themeOf(*this);
    g.setColour(theme.colors.accent);
    g.fillRoundedRectangle(getLocalBounds().toFloat(), (float)getHeight() * 0.5f);
    g.setColour(theme.colors.bg0);
    g.setFont(chipFont(theme));
    g.drawText(text_, getLocalBounds(), juce::Justification::centred);
}

// Test mode reads the words, so a scenario can check the chip names the place with no number, and where the chip
// stands, so it can check the chip hides no value.
void CardLayoutDropChip::addTestModeState(juce::DynamicObject& into) const {
    into.setProperty("text", text_);
    into.setProperty("chipBounds", getBounds().toString());
    into.setProperty("coversControl", coversControl_);
}

} // namespace synth::ui
