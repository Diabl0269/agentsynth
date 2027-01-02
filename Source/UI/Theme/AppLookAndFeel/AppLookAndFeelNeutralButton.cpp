#include "AppLookAndFeel.h"
#include "UI/Chrome/ToolbarButton/ToolbarButton.h"
#include "UI/Layout/FocusRing.h"
#include <algorithm>
#include <cmath>

namespace synth::theme {

// Concern: the neutral toolbar button (synth::ui::ToolbarButtonLook::Neutral), one chip holding glyph and caption, or
// one cell of a joined strip. docs/layout/chrome.md#neutral-chips.

namespace {
constexpr float kIconGrid = 24.0f; // the SVGs' viewBox
constexpr float kDisabledAlpha = 0.40f;
// A lit chip still answers the pointer: its fill leans this far towards its ink on hover and again on press.
constexpr float kLitLean = 0.08f;
constexpr float kWaitingEdge = 1.5f;

juce::Colour chipFill(const synth::ui::ToolbarButton& button, const Theme& theme) {
    const float hover = button.isEnabled() ? button.getHoverAmount() : 0.0f;
    const float press = button.isEnabled() ? button.getPressAmount() : 0.0f;
    const float lit = button.isEnabled() ? button.getLitAmount() : 0.0f;
    // A strip paints its own ground under its cells, so a resting cell adds nothing.
    const auto rest = button.isStripCell() ? theme.colors.textPrimary.withAlpha(0.0f) : synth::ui::neutralGround(theme);
    // Under a cell's wash lies the strip's ground: take it off, so a hovered cell and a hovered chip are one tone.
    const auto over = [&](juce::Colour wash) {
        if (!button.isStripCell())
            return wash;
        const float ground = synth::ui::neutralGround(theme).getFloatAlpha();
        return wash.withAlpha((wash.getFloatAlpha() - ground) / (1.0f - ground));
    };
    const auto idle = rest.interpolatedWith(over(synth::ui::neutralHover(theme)), hover)
                          .interpolatedWith(over(synth::ui::neutralPress(theme)), press);
    const auto litFill = button.getNeutralLitFill(theme);
    const auto lean = litFill.interpolatedWith(synth::ui::bestInkOn(theme, litFill), kLitLean * (hover + press));
    return idle.interpolatedWith(lean, lit);
}

void paintNeutralCaption(juce::Graphics& g, const synth::ui::ToolbarButton& button, juce::Rectangle<float> chip,
                         juce::Colour ink) {
    const auto& text = button.getShownCaption();
    const float amount = button.getCaptionAmount();
    if (text.isEmpty() || amount <= 0.0f)
        return;
    const auto spec = synth::ui::neutralChipSpec(button.getLayout());
    const auto font = AppLookAndFeel::uiSemiBoldFont(spec.captionSize);
    g.setColour(ink.withMultipliedAlpha(amount));
    g.setFont(font);
    // One line at its natural width: a chip still opening shows the start of the word, never a squeezed one.
    const int width = juce::GlyphArrangement::getStringWidthInt(font, text) + 2;
    g.drawText(text, juce::Rectangle<float>(chip.getX() + spec.captionX, chip.getY(), (float)width, chip.getHeight()),
               juce::Justification::centredLeft, false);
}

void paintNeutralGlyph(juce::Graphics& g, const synth::ui::ToolbarButton& button, const Theme& theme) {
    const auto spec = synth::ui::neutralChipSpec(button.getLayout());
    const auto cell = toolbarChipBounds(button).withWidth(spec.iconCell);
    const float alpha = button.isEnabled() ? 1.0f : kDisabledAlpha;
    const float lit = button.isEnabled() ? button.getLitAmount() : 0.0f;
    if (button.paintsOwnGlyph()) {
        const auto litInk = synth::ui::bestInkOn(theme, button.getNeutralLitFill(theme));
        const auto ink = theme.colors.textPrimary.interpolatedWith(litInk, lit)
                             .interpolatedWith(button.getNeutralLitFill(theme), button.getWaitingAmount())
                             .withMultipliedAlpha(alpha);
        button.paintOwnGlyph(g, cell, ink, button.showsLit());
        return;
    }
    const auto toScreen = toolbarIconTransform(button);
    if (lit < 1.0f)
        button.getArt(false).draw(g, toScreen, {}, alpha * (1.0f - lit));
    if (lit > 0.0f)
        button.getArt(true).draw(g, toScreen, {}, alpha * lit);
}
} // namespace

// The whole button across (less the divider's column in a strip), whole pixels down, so a chip in a taller row and one
// sized to its chip share the same rows.
juce::Rectangle<float> neutralChipBounds(const synth::ui::ToolbarButton& button) {
    const auto spec = synth::ui::neutralChipSpec(button.getLayout());
    const float height = std::min(spec.height, (float)button.getHeight());
    const float width = (float)(button.getWidth() - button.getDividerRoom());
    return {0.0f, std::floor(((float)button.getHeight() - height) * 0.5f), std::max(0.0f, width), height};
}

juce::AffineTransform neutralIconTransform(const synth::ui::ToolbarButton& button) {
    const auto spec = synth::ui::neutralChipSpec(button.getLayout());
    const auto chip = neutralChipBounds(button);
    return juce::AffineTransform::scale(spec.glyphBox / kIconGrid)
        .translated(chip.getX() + (spec.iconCell - spec.glyphBox) * 0.5f, chip.getCentreY() - spec.glyphBox * 0.5f);
}

// Nothing is painted outside the chip. The focus ring runs along the chip's inner edge, and a lit fill steps in from it
// as it eases in, so ring and fill never merge and neither reaches a neighbour or a divider.
void paintNeutralButton(juce::Graphics& g, const synth::ui::ToolbarButton& button, const Theme& theme) {
    const auto chip = neutralChipBounds(button);
    const auto spec = synth::ui::neutralChipSpec(button.getLayout());
    const float ring = button.getRingAmount();
    const float lit = button.isEnabled() ? button.getLitAmount() : 0.0f;
    const float waiting = button.isEnabled() ? button.getWaitingAmount() : 0.0f;
    {
        juce::Graphics::ScopedSaveState clip(g);
        juce::Path body;
        body.addRoundedRectangle(chip, spec.radius);
        g.reduceClipRegion(body);

        const float step = synth::ui::isFocusFillStepShownForTest() ? 1.0f : ring;
        const auto fillBox = synth::ui::focusSteppedFill(button, theme, chip, chip, std::max(lit, waiting) * step);
        g.setColour(chipFill(button, theme));
        const float radius = std::max(1.0f, spec.radius - (fillBox.getX() - chip.getX()));
        g.fillRoundedRectangle(fillBox, radius);
        if (waiting > 0.0f) {
            g.setColour(button.getNeutralLitFill(theme).withMultipliedAlpha(waiting));
            g.drawRoundedRectangle(fillBox.reduced(kWaitingEdge * 0.5f), std::max(1.0f, radius - kWaitingEdge * 0.5f),
                                   kWaitingEdge);
        }
        button.paintMarkUnderBorder(g);

        const auto litInk = synth::ui::bestInkOn(theme, button.getNeutralLitFill(theme));
        const auto rest = button.isEnabled() ? theme.colors.textPrimary : theme.colors.textDisabled;
        paintNeutralGlyph(g, button, theme);
        paintNeutralCaption(g, button, chip, rest.interpolatedWith(litInk, lit));
    }
    if (ring <= 0.0f)
        return;
    const float thickness = synth::ui::focusRingThickness(theme);
    g.setColour(theme.colors.accent.withMultipliedAlpha(ring));
    g.drawRoundedRectangle(chip.reduced(thickness * 0.5f), spec.radius - thickness * 0.5f, thickness);
}

} // namespace synth::theme
