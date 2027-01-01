#include "AppLookAndFeel.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/ColourSwatchButton.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/TextLinkButton.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/PopoverTheme.h"
#include <algorithm>

namespace synth::theme {

// Concern: the small shared controls that have no stock JUCE draw method: chips, piano-key toggles,
// colour swatches, text links and the fold arrow. Each has a free paint function taking a Theme (so a control outside
// any AppLookAndFeel paints with a default-constructed one) and an AppLookAndFeel member calling it.

const Theme& themeOf(const juce::Component& comp) {
    static const Theme defaultTheme;
    if (const auto* lf = dynamic_cast<const AppLookAndFeel*>(&comp.getLookAndFeel()))
        return isInPopover(comp) ? lf->getPopoverTheme() : lf->getTheme();
    static const Theme defaultPopoverTheme = popoverThemeOf(defaultTheme);
    return isInPopover(comp) ? defaultPopoverTheme : defaultTheme;
}

// Laid over the opaque page colour (bg0): a "glass" theme's surface is translucent
// (docs/layout/theme-authoring.md), and a window filled with it shows the OS window backing (or JUCE's default
// light-grey dialog background) through as flat grey. An opaque surface overlays to itself, unchanged.
juce::Colour windowBackgroundFor(const Theme& theme) {
    return theme.colors.bg0.withAlpha(1.0f).overlaidWith(theme.colors.surface);
}

namespace {
constexpr float kChipHoverShift = 0.12f;
constexpr float kChipPressShift = 0.25f;
constexpr float kChipLightFill = 0.7f;
constexpr float kChipWarningBorderAlpha = 0.7f;
constexpr float kKeyHoverWashAlpha = 0.10f;
constexpr float kKeyPressWashAlpha = 0.20f;
constexpr float kKeyNameMinScale = 0.5f; // how far a note name squeezes before it would be cut
constexpr float kSwatchHoverBrighten = 0.2f;
constexpr float kSwatchPressDarken = 0.15f;
constexpr float kSwatchHoverRingAlpha = 0.6f;
constexpr float kChipSuggestedShare = 0.24f;
constexpr float kChipSuggestedHoverShare = 0.38f;
constexpr float kSwatchHoverRingWidth = 1.5f;
constexpr float kTextLinkHoverBrighten = 0.3f;
constexpr float kTextLinkDisabledAlpha = 0.35f;
} // namespace

juce::Colour paintChip(juce::Graphics& g, juce::Rectangle<float> bounds, const Theme& theme, const ChipState& state) {
    const auto& c = theme.colors;
    const float radius = theme.metrics.cornerRadiusSmall;
    juce::Colour fill = state.active ? c.toolActive : (state.raised ? c.surfaceHi : c.surface);
    // Hover and press push the fill away from its own lightness, so a white chip on a light theme still
    // shows them (brighter() would leave it white).
    const bool light = fill.getPerceivedBrightness() > kChipLightFill;
    const float amount = state.down ? kChipPressShift : (state.hovered ? kChipHoverShift : 0.0f);
    fill = light ? fill.darker(amount) : fill.brighter(amount);
    const float suggested = state.active ? 0.0f : juce::jlimit(0.0f, 1.0f, state.suggested);
    if (suggested > 0.0f) {
        const float share = state.hovered || state.down ? kChipSuggestedHoverShare : kChipSuggestedShare;
        fill = fill.interpolatedWith(c.surface.interpolatedWith(c.accent, share), suggested);
    }
    g.setColour(fill);
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(controlEdge(c, fill)
                    .interpolatedWith(c.warning.withAlpha(kChipWarningBorderAlpha), state.warning)
                    .withMultipliedAlpha(1.0f - suggested));
    g.drawRoundedRectangle(bounds.reduced(0.5f), radius, theme.metrics.borderWidth);
    return fill;
}

juce::Colour AppLookAndFeel::drawChip(juce::Graphics& g, juce::Rectangle<float> bounds, const ChipState& state) {
    return paintChip(g, bounds, theme, state);
}

void paintKeyToggle(juce::Graphics& g, juce::ToggleButton& button, const Theme& theme, bool isBlackKey,
                    bool highlighted, bool down) {
    const auto& c = theme.colors;
    const float radius = theme.metrics.cornerRadiusSmall;
    const auto keyFill = isBlackKey ? c.pianoKeyBlack : c.pianoKeyWhite;
    const bool on = button.getToggleState();
    // A lit key is the accent to its edge: while its ring shows, the fill and rim step in from it.
    const auto full = button.getLocalBounds().toFloat().reduced(0.5f);
    const auto bounds = on ? synth::ui::focusSteppedFill(button, theme, full, button.getLocalBounds().toFloat()) : full;

    g.setColour(on ? c.accent : keyFill);
    g.fillRoundedRectangle(bounds, radius);
    if (down || highlighted) {
        g.setColour(c.textPrimary.withAlpha(down ? kKeyPressWashAlpha : kKeyHoverWashAlpha));
        g.fillRoundedRectangle(bounds, radius);
    }
    // .contrasting so the note name holds against either key fill and against the accent once on, in
    // every theme.
    g.setColour((on ? c.accent : keyFill).contrasting(0.9f));
    g.setFont(juce::Font(juce::FontOptions(juce::jlimit(7.0f, 10.0f, full.getHeight() - 6.0f))));
    // A sharp's key is narrow: the name is squeezed inside the edge, never cut short, and the edge is stroked after it
    // so a wider system font cannot paint over it.
    const int inset = juce::roundToInt(std::ceil(theme.metrics.borderWidth));
    g.drawFittedText(button.getButtonText(), button.getLocalBounds().reduced(inset, 0), juce::Justification::centred, 1,
                     kKeyNameMinScale);
    g.setColour(controlEdge(c, c.surface)); // also the line between neighbouring keys
    g.drawRoundedRectangle(bounds, radius, theme.metrics.borderWidth);
    synth::ui::paintFocusRing(g, button.getLocalBounds().toFloat(), button, radius);
}

void AppLookAndFeel::drawKeyToggle(juce::Graphics& g, juce::ToggleButton& button, bool isBlackKey,
                                   bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) {
    paintKeyToggle(g, button, theme, isBlackKey, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
}

void paintColourSwatch(juce::Graphics& g, const synth::ui::ColourSwatchButton& button, const Theme& theme,
                       bool highlighted, bool down) {
    const auto& c = theme.colors;
    const float radius = theme.metrics.cornerRadiusSmall;
    // The swatch can be any colour, the accent's among them: while the ring shows its fill steps in from it.
    const float inset = button.forceFocusRingForTest ? synth::ui::focusRingThickness(theme) + synth::ui::kFocusFillGap
                                                     : synth::ui::focusFillInset(button, theme);
    const auto bounds = button.getLocalBounds().toFloat().reduced(juce::jmax(1.0f, inset));
    const auto colour = button.colour;
    const bool hot = highlighted || down;

    g.setColour(down ? colour.darker(kSwatchPressDarken)
                     : (highlighted ? colour.brighter(kSwatchHoverBrighten) : colour));
    g.fillRoundedRectangle(bounds, radius);
    g.setColour(hot ? c.textPrimary.withAlpha(kSwatchHoverRingAlpha) : controlEdge(c, c.surface));
    // The resting edge sits on pixel centres, so a bright swatch does not wash half of it out.
    g.drawRoundedRectangle(hot ? bounds : bounds.reduced(0.5f), radius,
                           hot ? kSwatchHoverRingWidth : theme.metrics.borderWidth);
    (button.forceFocusRingForTest ? synth::ui::paintFocusRingAlways
                                  : synth::ui::paintFocusRing)(g, button.getLocalBounds().toFloat(), button, radius);
}

void AppLookAndFeel::drawColourSwatch(juce::Graphics& g, synth::ui::ColourSwatchButton& button,
                                      bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown) {
    paintColourSwatch(g, button, theme, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown);
}

namespace {

constexpr float kPillDisabledAlpha = 0.4f;
constexpr float kPrimaryHoverBrighten = 0.12f;
constexpr float kPrimaryPressDarken = 0.15f;

// A Secondary or Primary text button: a pill as wide as the control (callers size it to getIdealWidth, so it hugs its
// text; the shape never depends on the text), centred in the control's height and capped at the pill's own height, so a
// row shorter than a pill keeps its row. Hover and press
// ease through ButtonStateEase; a disabled pill dims and does not react.
void paintTextPill(juce::Graphics& g, juce::Button& button, const Theme& theme, bool highlighted, bool down,
                   synth::ui::TextLinkRole role) {
    const auto& c = theme.colors;
    const bool primary = role == synth::ui::TextLinkRole::Primary;
    const bool enabled = button.isEnabled();
    const juce::Font font = synth::ui::textLinkFont(role);
    const auto bounds = button.getLocalBounds().toFloat();
    const float height = std::min(
        bounds.getHeight(), (float)(primary ? synth::ui::kTextLinkPrimaryHeight : synth::ui::kTextLinkPillHeight));
    const float width = bounds.getWidth();
    const float x = bounds.getX();
    const juce::Rectangle<float> pill(x, bounds.getCentreY() - height * 0.5f, width, height);
    const float radius = primary ? theme.metrics.pillRadius : theme.metrics.cornerRadiusSmall;

    const auto amounts = synth::ui::ButtonStateEase::update(button, enabled && highlighted, enabled && down);
    const float dim = enabled ? 1.0f : kPillDisabledAlpha;
    const juce::Colour fill = synth::ui::ButtonStateEase::blend(amounts, [&](bool, bool hot, bool pressed) {
        if (primary)
            return pressed ? c.accent.darker(kPrimaryPressDarken)
                           : (hot ? c.accent.brighter(kPrimaryHoverBrighten) : c.accent);
        // The quiet pill is the card chip's own fill and shift (paintChip), so it reads as its sibling.
        const bool light = c.surfaceHi.getPerceivedBrightness() > kChipLightFill;
        const float amount = pressed ? kChipPressShift : (hot ? kChipHoverShift : 0.0f);
        return light ? c.surfaceHi.darker(amount) : c.surfaceHi.brighter(amount);
    });
    // A fill that would swallow the focus ring (the accent) stands in from it, the surface showing as a band between.
    const auto fillArea = primary ? synth::ui::focusSteppedFill(button, theme, pill, pill) : pill;
    g.setColour(fill.withMultipliedAlpha(dim));
    g.fillRoundedRectangle(fillArea, radius);
    if (!primary) {
        // Hover lifts the edge halfway to the text colour, so it only ever gains contrast.
        const auto border = synth::ui::ButtonStateEase::mix(controlEdge(c, fill), c.textPrimary, 0.5f * amounts.hover);
        g.setColour(border.withMultipliedAlpha(dim));
        g.drawRoundedRectangle(pill.reduced(0.5f), radius, theme.metrics.borderWidth);
    }
    g.setColour((primary ? c.iconInk : c.textPrimary).withMultipliedAlpha(dim));
    g.setFont(font);
    g.drawText(button.getButtonText(), pill.toNearestInt(), juce::Justification::centred, false);
    synth::ui::paintFocusRing(g, pill, button, radius);
}

} // namespace

void paintTextLink(juce::Graphics& g, juce::Button& button, const Theme& theme, juce::Justification justification,
                   bool highlighted, bool down, synth::ui::TextLinkRole role) {
    if (role != synth::ui::TextLinkRole::Link) {
        paintTextPill(g, button, theme, highlighted, down, role);
        return;
    }
    const auto* link = dynamic_cast<const synth::ui::TextLinkButton*>(&button);
    const bool upgrade = link != nullptr && link->isUpgradeHue();
    const auto& accent = upgrade ? theme.colors.hueViolet : theme.colors.accent;
    const bool enabled = button.isEnabled();
    const bool hot = enabled && highlighted;
    const juce::Font font = synth::ui::textLinkFont();
    const auto bounds = button.getLocalBounds();
    const int pad = synth::ui::kTextLinkPadX;

    // Where the text actually sits: inset by the pad from a justified edge, centred stays centred.
    const float width = std::min(juce::GlyphArrangement::getStringWidth(font, button.getButtonText()),
                                 (float)std::max(0, bounds.getWidth() - 2 * pad));
    const float x = justification.testFlags(juce::Justification::right)
                        ? (float)(bounds.getRight() - pad) - width
                        : (justification.testFlags(juce::Justification::horizontallyCentred)
                               ? (float)bounds.getCentreX() - width * 0.5f
                               : (float)(bounds.getX() + pad));
    const float top = (float)bounds.getCentreY() - font.getHeight() * 0.5f;
    const juce::Rectangle<float> textRect(x, top, width, font.getHeight());

    g.setColour(!enabled ? accent.withAlpha(kTextLinkDisabledAlpha)
                         : (hot ? accent.brighter(kTextLinkHoverBrighten) : accent));
    g.setFont(font);
    g.drawText(button.getButtonText(), textRect.getSmallestIntegerContainer(), juce::Justification::centredLeft, false);
    // The ring spans the control's full height, so a link sized to its ideal width has a ring flush with its bounds.
    const juce::Rectangle<float> ring = juce::Rectangle<float>(x - (float)pad, (float)bounds.getY(),
                                                               width + 2.0f * (float)pad, (float)bounds.getHeight())
                                            .getIntersection(bounds.toFloat());
    synth::ui::paintFocusRing(g, ring, button);
    if (!hot && !upgrade)
        return;
    g.setColour(hot ? accent.brighter(kTextLinkHoverBrighten) : accent);
    g.fillRect(x, textRect.getBottom(), width, 1.0f);
}

void AppLookAndFeel::drawTextLink(juce::Graphics& g, juce::Button& button, juce::Justification justification,
                                  bool shouldDrawButtonAsHighlighted, bool shouldDrawButtonAsDown,
                                  synth::ui::TextLinkRole role) {
    paintTextLink(g, button, theme, justification, shouldDrawButtonAsHighlighted, shouldDrawButtonAsDown, role);
}

void paintDisclosureChevron(juce::Graphics& g, juce::Rectangle<float> area, float openness, juce::Colour colour) {
    juce::Path p;
    p.addTriangle(area.getX(), area.getY(), area.getRight(), area.getY(), area.getCentreX(), area.getBottom());
    p.applyTransform(juce::AffineTransform::rotation(-juce::MathConstants<float>::halfPi * (1.0f - openness),
                                                     area.getCentreX(), area.getCentreY()));
    g.setColour(colour);
    g.fillPath(p);
}

juce::Colour disclosureChevronColour(const Theme& theme, bool highlighted) {
    return highlighted ? theme.colors.textPrimary : theme.colors.textMuted;
}

void paintDisclosureChevron(juce::Graphics& g, juce::Rectangle<float> area, float openness, const Theme& theme,
                            bool highlighted) {
    paintDisclosureChevron(g, area, openness, disclosureChevronColour(theme, highlighted));
}

void AppLookAndFeel::drawDisclosureChevron(juce::Graphics& g, juce::Rectangle<float> area, float openness,
                                           bool highlighted) {
    paintDisclosureChevron(g, area, openness, theme, highlighted);
}

} // namespace synth::theme
