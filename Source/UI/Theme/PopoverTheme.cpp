// PopoverTheme.cpp -- the popover's own theme, and the panel and shadow every popover window draws.
#include "PopoverTheme.h"
#include "AppLookAndFeel/AppLookAndFeel.h"
#include "ReadableText.h"

namespace synth::theme {

namespace {
const juce::Identifier kPopoverSurface{"popoverSurface"};
constexpr float kGroundLift = 0.10f;
constexpr float kHoverLift = 0.18f;
constexpr float kLightHoverShade = 0.09f;
constexpr double kEdgeContrast = 3.0;
constexpr double kDisabledContrast = 2.6; // about what disabled text has on a card
constexpr float kShadowAlpha = 0.55f;
constexpr int kShadowRadius = 18;
constexpr int kShadowDrop = 6;
static_assert(kPopoverShadowReach == kShadowRadius + kShadowDrop);
} // namespace

PopoverColours derivePopoverColours(const Colors& c) {
    const auto card = c.bg0.withAlpha(1.0f).overlaidWith(c.surface);
    const auto ink = c.textPrimary.withAlpha(1.0f);
    const bool light = contrastBetween(card, juce::Colours::black) > contrastBetween(card, juce::Colours::white);
    PopoverColours out;
    out.ground = light ? card : card.interpolatedWith(ink, kGroundLift);
    out.hover = card.interpolatedWith(ink, light ? kLightHoverShade : kHoverLift);
    out.edge = nudgeToContrast(card.interpolatedWith(ink, 0.35f), {card}, kEdgeContrast);
    return out;
}

Theme popoverThemeOf(const Theme& theme) {
    Theme t = theme;
    auto& c = t.colors;
    c.surface = c.popoverGround.withAlpha(1.0f);
    c.surfaceHi = c.popoverHover.withAlpha(1.0f);
    c.border = c.popoverEdge;
    c.textMuted = nudgeToReadable(c.textMuted, {c.surface, c.surfaceHi});
    c.textDisabled = nudgeToContrast(c.textDisabled, {c.surface}, kDisabledContrast);
    return t;
}

void markPopoverSurface(juce::Component& host) { host.getProperties().set(kPopoverSurface, true); }

bool isInPopover(const juce::Component& comp) {
    for (const auto* c = &comp; c != nullptr; c = c->getParentComponent())
        if (c->getProperties().contains(kPopoverSurface))
            return true;
    return false;
}

void fillPopoverContent(juce::Graphics& g, const juce::Component& content) {
    g.fillAll(windowBackgroundFor(themeOf(content)));
}

void drawPopoverShadow(juce::Graphics& g, const juce::Path& outline) {
    juce::DropShadow(juce::Colours::black.withAlpha(kShadowAlpha), kShadowRadius, {0, kShadowDrop})
        .drawForPath(g, outline);
}

void paintPopoverPanel(juce::Graphics& g, const juce::Path& outline, const Theme& theme) {
    g.setColour(theme.colors.surface);
    g.fillPath(outline);
    g.setColour(theme.colors.border);
    g.strokePath(outline, juce::PathStrokeType(1.0f));
}

} // namespace synth::theme
