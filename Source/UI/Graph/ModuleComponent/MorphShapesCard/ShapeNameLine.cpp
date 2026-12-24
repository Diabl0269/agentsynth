// ShapeNameLine.cpp -- see ShapeNameLine.h.
#include "ShapeNameLine.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr double kSwapMs = 160.0;
constexpr float kMarkSize = 9.0f;
constexpr float kPad = 5.0f;
constexpr float kGap = 6.0f;
constexpr float kArrowWidth = 7.0f;
constexpr float kFontHeight = 12.5f;
constexpr const char* kNote = "Dashed: what plays";

juce::Font nameFont() { return juce::Font(juce::FontOptions(kFontHeight, juce::Font::bold)); }
juce::Font noteFont() { return juce::Font(juce::FontOptions(11.0f)); }
} // namespace

ShapeNameLine::ShapeNameLine()
    : juce::Button("Shown shape") {
    setTooltip("Shown shape: choose which shape the curve edits, or the blend");
    setWantsKeyboardFocus(true);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
    fade_.jumpTo(1.0f);
    fade_.onFrame = [this] { repaint(); };
}

void ShapeNameLine::setShown(Shown shown) {
    const bool sameLook = shown.name == shown_.name && (shown.colour != nullptr) == (shown_.colour != nullptr);
    if (!sameLook)
        before_ = std::move(shown_);
    shown_ = std::move(shown);
    setTitle("Shown shape, " + shown_.name);
    repaint();
    if (sameLook)
        return;
    fade_.jumpTo(0.0f);
    fade_.fadeTo(1.0f, kSwapMs, easeOutCubic);
}

void ShapeNameLine::paintName(juce::Graphics& g, const Shown& shown, float alpha, bool highlighted) const {
    if (alpha <= 0.0f || shown.name.isEmpty())
        return;
    const auto& colors = synth::theme::themeOf(*this).colors;
    const auto area = getLocalBounds().toFloat();
    const auto mark =
        juce::Rectangle<float>(kMarkSize, kMarkSize).withCentre({kPad + kMarkSize * 0.5f, area.getCentreY()});
    if (shown.colour) {
        g.setColour(shown.colour().withMultipliedAlpha(alpha));
        g.fillEllipse(mark);
    } else {
        g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
        g.drawEllipse(mark.reduced(1.0f), 2.0f);
    }
    const auto font = nameFont();
    const float left = mark.getRight() + kGap;
    const float noteWidth = juce::GlyphArrangement::getStringWidth(noteFont(), kNote) + kGap;
    const float room = area.getRight() - left - kGap - kArrowWidth - kPad - noteWidth;
    const float width =
        juce::jmin(juce::jmax(0.0f, room), juce::GlyphArrangement::getStringWidth(font, shown.name) + 1.0f);
    g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
    g.setFont(font);
    g.drawText(shown.name, juce::Rectangle<float>(left, 0.0f, width, area.getHeight()),
               juce::Justification::centredLeft, true);
    juce::Path arrow;
    const float x = left + width + kGap;
    const float y = area.getCentreY();
    arrow.startNewSubPath(x, y - 1.75f);
    arrow.lineTo(x + kArrowWidth * 0.5f, y + 1.75f);
    arrow.lineTo(x + kArrowWidth, y - 1.75f);
    g.setColour((highlighted ? colors.textPrimary : colors.textMuted).withMultipliedAlpha(alpha));
    g.strokePath(arrow, juce::PathStrokeType(1.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void ShapeNameLine::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto area = getLocalBounds().toFloat();
    if (highlighted || down) {
        g.setColour(theme.colors.textPrimary.withAlpha(down ? 0.12f : 0.07f));
        g.fillRoundedRectangle(area, theme.metrics.cornerRadiusSmall);
    }
    paintName(g, before_, 1.0f - fade_.alpha(), highlighted);
    paintName(g, shown_, fade_.alpha(), highlighted);
    if (const float note = note_.value(); note > 0.0f) {
        g.setColour(theme.colors.textMuted.withMultipliedAlpha(note));
        g.setFont(noteFont());
        g.drawText(kNote, area.withTrimmedRight(kPad), juce::Justification::centredRight, false);
    }
    paintFocusRing(g, area, *this, theme.metrics.cornerRadiusSmall);
}

} // namespace synth::ui
