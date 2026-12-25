#include "AppLookAndFeel.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/IconTileDepth.h"

namespace synth::theme {

// Concern: the top bar's button (synth::ui::ToolbarButton): ground, group-coloured chip, multi-role
// glyph and its hover motion, caption. docs/layout/chrome.md#toolbar.

namespace {
constexpr float kChipTop = 4.0f;
constexpr float kIconGrid = 24.0f; // the SVGs' viewBox
constexpr float kCaptionGap = 2.0f;
constexpr float kCaptionHeight = 13.0f;
// The faint pill behind a lit inline button's chip and caption, as a share of the group colour.
constexpr float kInlinePillAlpha = 0.12f;
constexpr float kCaptionSideInset = 2.0f;
// The chip's group-colour alpha at rest and on hover: dark themes, then light ones (where a stronger
// tint would cost the icon its 3:1 against the chip).
constexpr float kChipRestDark = 0.16f;
constexpr float kChipHoverDark = 0.26f;
constexpr float kChipRestLight = 0.10f;
constexpr float kChipHoverLight = 0.16f;
constexpr float kGroundHoverAlpha = 0.60f;
constexpr float kGroundPressAlpha = 0.85f;
constexpr float kDisabledIconAlpha = 0.40f;

// The chip of an icon-only inline button standing in `full` (its local bounds): centred both ways.
juce::Rectangle<float> toolbarIconChipIn(juce::Rectangle<float> full) {
    const auto spec = synth::ui::toolbarChipSpec(synth::ui::ToolbarButtonLayout::Inline);
    return {full.getCentreX() - spec.chipWidth * 0.5f, juce::jmax(0.0f, (full.getHeight() - spec.chipHeight) * 0.5f),
            spec.chipWidth, spec.chipHeight};
}
} // namespace

// Stacked, with a caption, the chip sits 4 px from the top and the caption 2 px under it; without one (narrow
// mode drops the text) the chip is centred in the button. Inline, the chip is centred vertically and sits at the
// left with a caption, or in the middle without one.
juce::Rectangle<float> toolbarChipBounds(const synth::ui::ToolbarButton& button) {
    if (button.isNeutral())
        return neutralChipBounds(button);
    const auto spec = synth::ui::toolbarChipSpec(button.getLayout());
    const auto full = button.getLocalBounds().toFloat();
    const float middleY = juce::jmax(0.0f, (full.getHeight() - spec.chipHeight) * 0.5f);
    if (button.isInline()) {
        if (button.getButtonText().isEmpty() && button.getLayout() == synth::ui::ToolbarButtonLayout::Inline)
            return toolbarIconChipIn(full);
        const float room = synth::ui::toolbarChipRingRoom(button.getLayout());
        const float x = button.getButtonText().isEmpty()
                            ? full.getCentreX() - spec.chipWidth * 0.5f
                            : spec.inlineLeftInset + room + button.getInlineContentOffset();
        return {x, middleY, spec.chipWidth, spec.chipHeight};
    }
    const float top = button.getButtonText().isNotEmpty() ? kChipTop : middleY;
    return {full.getCentreX() - spec.chipWidth * 0.5f, top, spec.chipWidth, spec.chipHeight};
}

juce::AffineTransform toolbarIconTransform(const synth::ui::ToolbarButton& button) {
    if (button.isNeutral())
        return neutralIconTransform(button);
    const auto chip = toolbarChipBounds(button);
    const float glyph = synth::ui::toolbarChipSpec(button.getLayout()).glyphSize;
    return juce::AffineTransform::scale(glyph / kIconGrid)
        .translated(chip.getCentreX() - glyph * 0.5f, chip.getCentreY() - glyph * 0.5f);
}

namespace {
// The box a toolbar button's ground, lit pill and focus ring share, so nothing the button paints shows outside
// its ring: the local bounds less the 1 px the ring stands in, at the theme's pill radius.
juce::Rectangle<float> toolbarBodyRect(const synth::ui::ToolbarButton& button) {
    return button.getLocalBounds().toFloat().reduced(1.0f);
}

// The box behind the ground and the lit pill, and its corner radius. A captioned inline button's is exactly as tall as
// its icon square, with the square's corners, from the square to the end of the caption; any other button's is the
// body.
std::pair<juce::Rectangle<float>, float> toolbarBackdrop(const synth::ui::ToolbarButton& button, const Theme& theme) {
    const auto body = toolbarBodyRect(button);
    if (!button.isInline())
        return {body, theme.metrics.pillRadius};
    const auto chip = toolbarChipBounds(button);
    if (button.getButtonText().isEmpty()) // an icon-only inline chip is its tile, with its ring room around it
        return {chip, synth::ui::toolbarChipSpec(button.getLayout()).chipRadius};
    // A centred button (Add Track) stops as far short of its right edge as its content stands in from the left.
    const float room = synth::ui::toolbarChipRingRoom(button.getLayout());
    return {chip.withRight(body.getRight() - room - button.getInlineContentOffset()),
            synth::ui::toolbarChipSpec(button.getLayout()).chipRadius};
}

// The corner radius of the focus ring and the clip. A captioned inline chip stands on the body's left edge, where the
// pill radius would cut its left corners rounder than its right ones: there the clip's outer corner (radius plus half
// the ring) stays inside the chip's own.
float toolbarBodyRadius(const synth::ui::ToolbarButton& button, const Theme& theme) {
    if (!button.isInline())
        return theme.metrics.pillRadius;
    const float chipRadius = synth::ui::toolbarChipSpec(button.getLayout()).chipRadius;
    return juce::jmax(0.0f, chipRadius - synth::ui::focusRingThickness(theme));
}

// A lit chip is filled with the group colour to the button's edge, which would swallow the ring: while the ring shows,
// the fill steps in from it by the ring's stroke and the shared gap, in step with the chip lighting (the glyph keeps
// its size and place).
juce::Rectangle<float> steppedInChip(const synth::ui::ToolbarButton& button, juce::Rectangle<float> chip, float lit,
                                     const Theme& theme) {
    return synth::ui::focusSteppedFill(button, theme, chip, toolbarBodyRect(button), lit);
}

void paintToolbarGround(juce::Graphics& g, const synth::ui::ToolbarButton& button, const Theme& theme) {
    const auto ground = toolbarGroundColour(button, theme);
    if (ground.isTransparent())
        return;
    g.setColour(ground);
    const auto [box, radius] = toolbarBackdrop(button, theme);
    g.fillRoundedRectangle(box, radius);
}

// The chip's alpha eases from rest to hover and then, as a toggle lights, on to solid.
float toolbarChipAlpha(const synth::ui::ToolbarButton& button, const Theme& theme) {
    const float rest = theme.isDark ? kChipRestDark : kChipRestLight;
    const float hover = theme.isDark ? kChipHoverDark : kChipHoverLight;
    const float a = rest + (hover - rest) * button.getHoverAmount();
    return a + (1.0f - a) * button.getLitAmount();
}

} // namespace

juce::Colour toolbarGroundColour(const synth::ui::ToolbarButton& button, const Theme& theme) {
    const float hover = button.getHoverAmount();
    if (!button.isEnabled() || hover <= 0.0f)
        return juce::Colours::transparentBlack;
    const float alpha = kGroundHoverAlpha * hover + (kGroundPressAlpha - kGroundHoverAlpha) * button.getPressAmount();
    return theme.colors.surfaceHi.withAlpha(alpha);
}

juce::Colour toolbarChipColour(const synth::ui::ToolbarButton& button, const Theme& theme) {
    const auto hue = synth::ui::toolbarGroupHue(theme, button.getGroup());
    const auto fill = synth::ui::toolbarLitFill(theme, button.getGroup());
    return hue.interpolatedWith(fill, button.getLitAmount()).withAlpha(toolbarChipAlpha(button, theme));
}

namespace {
void paintToolbarCaption(juce::Graphics& g, const synth::ui::ToolbarButton& button, const Theme& theme,
                         juce::Rectangle<float> chip) {
    const auto text = button.getButtonText();
    if (text.isEmpty())
        return;
    const auto& c = theme.colors;
    const auto spec = synth::ui::toolbarChipSpec(button.getLayout());
    // Captions are never coloured: muted at rest, primary on hover, press and when lit.
    const float hot = juce::jmax(button.getHoverAmount(), button.getLitAmount());
    const auto colour = button.isEnabled() ? c.textMuted.interpolatedWith(c.textPrimary, hot) : c.textDisabled;
    g.setColour(colour);
    g.setFont(AppLookAndFeel::uiSemiBoldFont(spec.captionSize));
    if (button.isInline()) {
        const float left = chip.getRight() + spec.inlineGap;
        const juce::Rectangle<float> area(left, 0.0f, juce::jmax(0.0f, (float)button.getWidth() - left),
                                          (float)button.getHeight());
        g.drawFittedText(text, area.toNearestInt(), juce::Justification::centredLeft, 1);
        return;
    }
    const juce::Rectangle<float> area(kCaptionSideInset, chip.getBottom() + kCaptionGap,
                                      juce::jmax(0.0f, (float)button.getWidth() - 2.0f * kCaptionSideInset),
                                      kCaptionHeight);
    g.drawFittedText(text, area.toNearestInt(), juce::Justification::centred, 1);
}

// A lit captioned inline button sits on a faint pill of its group colour, so the name reads as lit too.
void paintInlineLitPill(juce::Graphics& g, const synth::ui::ToolbarButton& button, const Theme& theme) {
    const float lit = button.isEnabled() ? button.getLitAmount() : 0.0f;
    if (!button.isInline() || button.getButtonText().isEmpty() || lit <= 0.0f)
        return;
    g.setColour(synth::ui::toolbarGroupHue(theme, button.getGroup()).withAlpha(kInlinePillAlpha * lit));
    const auto [box, radius] = toolbarBackdrop(button, theme);
    g.fillRoundedRectangle(box, radius);
}
} // namespace

// The press squash scales chip and glyph together about the chip's centre; the hover lift and the
// per-part motions apply to the glyph only. Rest and lit art cross-fade with the lit tween, so a
// toggle's glyph turns ink while its chip fills.
void paintToolbarButton(juce::Graphics& g, const synth::ui::ToolbarButton& button, const Theme& theme) {
    if (button.isNeutral()) {
        paintNeutralButton(g, button, theme);
        return;
    }
    // Everything is clipped to the ring, so a chip corner or a Rich glow never shows outside it. The ring is a stroke
    // of the body rect's inset by half its thickness, so its outer corner radius is the pill radius plus half the
    // thickness. While the ring shows, the clip is the stroke's centre line instead: a fill ends under the ring, so
    // its antialiased edge never mixes into the ring's outermost pixels as a fringe of the chip's colour.
    const float halfRing = synth::ui::focusRingThickness(theme) * 0.5f;
    const float radius = toolbarBodyRadius(button, theme);
    juce::Path body;
    if (synth::ui::showsFocusRing(button))
        body.addRoundedRectangle(toolbarBodyRect(button).reduced(halfRing), radius);
    else
        body.addRoundedRectangle(toolbarBodyRect(button), radius + halfRing);
    {
        juce::Graphics::ScopedSaveState clipToBody(g);
        g.reduceClipRegion(body);

        paintToolbarGround(g, button, theme);
        paintInlineLitPill(g, button, theme);

        const auto chip = toolbarChipBounds(button);
        const auto squash = button.getChipSquash();
        const auto squashTransform =
            juce::AffineTransform::scale(squash.x, squash.y, chip.getCentreX(), chip.getCentreY());
        const bool enabled = button.isEnabled();

        // A notched button's mark goes over the chip's fills and under its ring.
        const auto paintMark = [&g, &button] { button.paintMarkUnderBorder(g); };

        if (enabled) {
            // The Rich layers (shadow and glow under, wash and ring over) come from the shared tile painter;
            // at Soft and Flat the chip is the plain fill it always was.
            const auto hue = synth::ui::toolbarGroupHue(theme, button.getGroup());
            const float lit = button.getLitAmount();
            const auto fillChip = steppedInChip(button, chip, lit, theme);
            const float chipRadius = juce::jmin(synth::ui::toolbarChipSpec(button.getLayout()).chipRadius,
                                                fillChip.getWidth() * 0.5f, fillChip.getHeight() * 0.5f);
            const auto tile = fillChip.transformedBy(squashTransform);
            paintIconTileUnder(g, tile, chipRadius, hue, lit, theme);
            juce::Path chipPath;
            chipPath.addRoundedRectangle(fillChip, chipRadius);
            chipPath.applyTransform(squashTransform);
            g.setColour(toolbarChipColour(button, theme));
            g.fillPath(chipPath);
            paintIconTileOver(g, tile, chipRadius, hue, lit, 1.0f - lit, theme, paintMark);
        } else {
            paintMark();
        }

        const auto iconToScreen =
            toolbarIconTransform(button).translated(0.0f, -button.getIconLift()).followedBy(squashTransform);
        const std::array<juce::AffineTransform, 2> parts = {button.getPartTransform(0), button.getPartTransform(1)};
        const float alpha = enabled ? 1.0f : kDisabledIconAlpha;
        const float lit = enabled ? button.getLitAmount() : 0.0f;
        if (lit < 1.0f)
            button.getArt(false).draw(g, iconToScreen, parts, alpha * (1.0f - lit));
        if (lit > 0.0f)
            button.getArt(true).draw(g, iconToScreen, parts, alpha * lit);

        if (button.hasLoopingGlyph()) {
            // Pulse and glow take the amber role, the spark its own pink; a lit chip is solid group colour, so they
            // turn ink.
            const auto& c = theme.colors;
            const juce::Colour spark = theme.isDark ? juce::Colour(0xffff7ab6) : c.hueRose;
            const auto litInk = synth::ui::toolbarLitInk(theme, button.getGroup());
            synth::ui::paintToolbarAiParts(g, iconToScreen, button.getLoopFrame(),
                                           {c.hueAmber.interpolatedWith(litInk, lit),
                                            c.hueAmber.interpolatedWith(litInk, lit),
                                            spark.interpolatedWith(litInk, lit)},
                                           alpha);
        }

        paintToolbarCaption(g, button, theme, chip);
    }
    synth::ui::paintFocusRing(g, toolbarBodyRect(button), button, toolbarBodyRadius(button, theme));
}

void AppLookAndFeel::drawToolbarButton(juce::Graphics& g, synth::ui::ToolbarButton& button,
                                       bool /*shouldDrawButtonAsHighlighted*/, bool /*shouldDrawButtonAsDown*/) {
    paintToolbarButton(g, button, theme);
}

} // namespace synth::theme
