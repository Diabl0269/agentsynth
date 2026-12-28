#include "BoxIconButton.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/PopoverTheme.h"

namespace synth::ui {

namespace {

constexpr float kBox = 24.0f;
constexpr float kStroke = 1.8f;
constexpr float kCorner = 5.0f;

const char* glyphText(BoxGlyph glyph) {
    switch (glyph) {
    case BoxGlyph::select:
        return "M6 3L19 12L12.5 13.5L9 20Z";
    case BoxGlyph::grow:
        return "M14 4H20V10M20 4L13 11M10 20H4V14M4 20L11 13";
    case BoxGlyph::shrink:
        return "M20 11H13V4M13 11L20 4M4 13H11V20M11 13L4 20";
    case BoxGlyph::magnet:
        return "M6 4V12A6 6 0 0 0 18 12V4H14V12A2 2 0 0 1 10 12V4Z";
    case BoxGlyph::plus:
        return "M12 5V19M5 12H19";
    case BoxGlyph::fullHeight:
        return "M4 20H20M12 16V4M7 9L12 4L17 9";
    case BoxGlyph::centre:
        return "M3 12H21M12 3V9M12 21V15M9 6L12 9L15 6M9 18L12 15L15 18";
    case BoxGlyph::joinEnds:
        return "M3 16C6 16 7 8 12 8S18 16 21 16";
    case BoxGlyph::reverse:
        return "M4 8H18L14 4M20 16H6L10 20";
    case BoxGlyph::flip:
        return "M3 12H21M7 9L12 4L17 9M7 15L12 20L17 15";
    }
    return "";
}

} // namespace

juce::Path boxGlyphPath(BoxGlyph glyph) { return juce::Drawable::parseSVGPath(glyphText(glyph)); }

void strokeBoxIcon(juce::Graphics& g, juce::Path icon, juce::Rectangle<float> area, juce::Colour colour) {
    const float scale = juce::jmin(area.getWidth(), area.getHeight()) / kBox;
    icon.applyTransform(juce::AffineTransform::scale(scale).translated(area.getCentreX() - kBox * scale * 0.5f,
                                                                       area.getCentreY() - kBox * scale * 0.5f));
    g.setColour(colour);
    g.strokePath(icon,
                 juce::PathStrokeType(kStroke * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

BoxIconButton::BoxIconButton(const juce::String& name, juce::Path icon, float iconSize)
    : juce::Button(name)
    , icon_(std::move(icon))
    , iconSize_(iconSize) {
    setTitle(name);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

void BoxIconButton::setIcon(juce::Path icon) {
    icon_ = std::move(icon);
    repaint();
}

void BoxIconButton::setShowsName(bool shows) {
    showsName_ = shows;
    repaint();
}

void BoxIconButton::buttonStateChanged() {
    hover_.setShown(isOver() || isDown());
    lit_.setShown(getToggleState());
}

void BoxIconButton::paintButton(juce::Graphics& g, bool, bool) {
    const auto& theme = theme::themeOf(*this);
    const auto& c = theme.colors;
    const auto bounds = getLocalBounds().toFloat().reduced(1.0f);
    const float lit = getToggleState() == lit_.isShown() ? lit_.value() : (getToggleState() ? 1.0f : 0.0f);
    if (hover_.value() > 0.0f) {
        g.setColour(c.textPrimary.withAlpha(0.10f * hover_.value()));
        g.fillRoundedRectangle(bounds, kCorner);
    }
    if (lit > 0.0f) {
        g.setColour(c.accent.withMultipliedAlpha(lit));
        g.fillRoundedRectangle(focusSteppedFill(*this, theme, bounds, bounds, lit), kCorner);
    }
    const auto rest = isEnabled() ? c.textPrimary : c.textDisabled;
    const auto ink = rest.interpolatedWith(c.bg0, lit);
    auto area = bounds;
    if (showsName_) {
        const auto iconArea = area.removeFromLeft(area.getHeight() + 2.0f);
        strokeBoxIcon(g, icon_, iconArea.withSizeKeepingCentre(iconSize_, iconSize_), ink);
        g.setFont(theme::AppLookAndFeel::uiFont(11.0f));
        g.drawText(getName(), area, juce::Justification::centredLeft, true);
    } else {
        strokeBoxIcon(g, icon_, area.withSizeKeepingCentre(iconSize_, iconSize_), ink);
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this, kCorner);
}

} // namespace synth::ui
