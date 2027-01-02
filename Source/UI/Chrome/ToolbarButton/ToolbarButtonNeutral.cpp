// ToolbarButtonNeutral.cpp -- the neutral look of a toolbar button (docs/layout/chrome.md#neutral-chips): its colours
// and metrics, its ring and caption tweens. AppLookAndFeelNeutralButton.cpp paints it.
#include "ToolbarButton.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/FocusVisible.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TrackColour.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// The text colour's share in the ground, the hovered and the pressed wash and the divider; a light theme needs less.
constexpr float kGroundDark = 0.10f;
constexpr float kGroundLight = 0.09f;
constexpr float kHoverDark = 0.19f;
constexpr float kHoverLight = 0.17f;
constexpr float kPressDark = 0.26f;
constexpr float kPressLight = 0.24f;
constexpr float kDividerAlpha = 0.16f;
// The lit glyph's soft shapes are ink at this alpha.
constexpr float kLitSoft = 0.4f;
// The focus ring fades like a hover; the caption slides with the bar's own slides.
constexpr double kRingInMs = 110.0;
constexpr double kRingOutMs = 90.0;
constexpr double kCaptionMs = 160.0;

// Single-tint icons are pure white shapes that the art recolours by that very colour, so no other role may be it.
juce::Colour notPureWhite(juce::Colour colour) {
    return colour == juce::Colours::white ? juce::Colour(0xfffefefe) : colour;
}
} // namespace

NeutralChipSpec neutralChipSpec(ToolbarButtonLayout layout) {
    if (layout == ToolbarButtonLayout::InlineCompact || layout == ToolbarButtonLayout::InlineStrip)
        return {20.0f, 6.0f, 24.0f, 14.0f, 11.5f, 22.0f, 7.0f};
    return {24.0f, 7.0f, 28.0f, 18.0f, 11.5f, 27.0f, 9.0f};
}

juce::Colour neutralGround(const synth::theme::Theme& theme) {
    return theme.colors.textPrimary.withAlpha(theme.isDark ? kGroundDark : kGroundLight);
}
juce::Colour neutralHover(const synth::theme::Theme& theme) {
    return theme.colors.textPrimary.withAlpha(theme.isDark ? kHoverDark : kHoverLight);
}
juce::Colour neutralPress(const synth::theme::Theme& theme) {
    return theme.colors.textPrimary.withAlpha(theme.isDark ? kPressDark : kPressLight);
}
juce::Colour neutralDivider(const synth::theme::Theme& theme) {
    return theme.colors.textPrimary.withAlpha(kDividerAlpha);
}

juce::Colour bestInkOn(const synth::theme::Theme& theme, juce::Colour fill) {
    const auto& c = theme.colors;
    const juce::Colour candidates[] = {c.iconInk, c.iconPaper, c.textPrimary, c.bg0};
    auto best = candidates[0];
    for (const auto& candidate : candidates)
        if (colourContrast(candidate, fill) > colourContrast(best, fill))
            best = candidate;
    return best;
}

juce::Colour detailBetween(juce::Colour ink, juce::Colour fill) {
    auto best = ink.interpolatedWith(fill, 0.5f);
    float bestScore = 0.0f;
    for (int step = 1; step < 20; ++step) {
        const auto tone = ink.interpolatedWith(fill, (float)step * 0.05f);
        const float score = std::min(colourContrast(tone, ink), colourContrast(tone, fill));
        if (score > bestScore) {
            bestScore = score;
            best = tone;
        }
    }
    return best;
}

void ToolbarButton::setLook(ToolbarButtonLook look) {
    if (look == look_)
        return;
    look_ = look;
    shownCaption_ = getButtonText();
    caption_.target = caption_.value = shownCaption_.isNotEmpty() ? 1.0f : 0.0f;
    refreshArt();
}

void ToolbarButton::setStripCell(bool isCell, bool dividerAfter) {
    stripCell_ = isCell;
    dividerRoom_ = isCell && dividerAfter ? 1 : 0;
    repaint();
}

void ToolbarButton::setLitColour(std::optional<juce::Colour> colour) {
    litColour_ = colour;
    refreshArt();
}

juce::Colour ToolbarButton::getNeutralLitFill(const synth::theme::Theme& theme) const {
    return litColour_.value_or(theme.colors.accent);
}

// At rest the icon's shapes are the text colour, its details cut out in the page colour; lit, they are the ink that
// reads on the fill and the details take the fill.
void ToolbarButton::buildNeutralArt(synth::theme::AppLookAndFeel& lf) {
    const auto& theme = lf.getTheme();
    const auto art = [&](juce::Colour ink, juce::Colour cut, float soft) {
        const synth::theme::IconRoleColours roles{notPureWhite(ink), notPureWhite(ink).withMultipliedAlpha(soft),
                                                  notPureWhite(cut), notPureWhite(detailBetween(ink, cut))};
        auto icon = lf.getRoleIcon(icon_, roles);
        if (icon != nullptr)
            icon->replaceColour(juce::Colours::white, ink);
        return splitToolbarIconArt(std::move(icon));
    };
    const auto fill = getNeutralLitFill(theme);
    restArt_ = art(theme.colors.textPrimary, theme.colors.bg0, synth::theme::kRoleSoftAlpha);
    litArt_ = art(bestInkOn(theme, fill), fill, kLitSoft);
}

int ToolbarButton::neutralWidthFor(const juce::String& caption) const {
    const auto spec = neutralChipSpec(layout_);
    if (caption.isEmpty())
        return (int)spec.iconCell + dividerRoom_;
    const auto font = synth::theme::AppLookAndFeel::uiSemiBoldFont(spec.captionSize);
    return (int)std::ceil(spec.captionX + spec.captionRightPad) +
           juce::GlyphArrangement::getStringWidthInt(font, caption) + 1 + dividerRoom_;
}

float ToolbarButton::getActivity() const noexcept {
    return std::max({hover_.value, press_.value, lit_.value, ring_.value, wait_.value});
}

void ToolbarButton::stateFrame() {
    if (isNeutral())
        getProperties().set(kFocusFillRingedProperty, ring_.value > 0.0f);
    repaint();
    if (onStateFrame)
        onStateFrame();
}

void ToolbarButton::setKeyRingMarked(bool marked) {
    keyRingMarked_ = marked;
    syncRing();
    repaint();
}

void ToolbarButton::syncRing() {
    if (!isNeutral())
        return;
    const bool ringed = (keyRingMarked_ && focusMarksShown()) || showsFocusRing(*this);
    retarget(ring_, ringed ? 1.0f : 0.0f, kRingInMs, kRingOutMs);
}

// The caption that leaves stays painted, fading, while the width closes over it.
void ToolbarButton::slideCaption(const juce::String& caption) {
    if (caption.isNotEmpty())
        shownCaption_ = caption;
    retarget(caption_, caption.isNotEmpty() ? 1.0f : 0.0f, kCaptionMs, kCaptionMs);
}

int ToolbarButton::getEasedWidth(int iconOnly, int captioned) const {
    const float open = prefersReducedMotion() ? caption_.target : caption_.value;
    return iconOnly + (int)std::lround(open * (float)(captioned - iconOnly));
}

} // namespace synth::ui
