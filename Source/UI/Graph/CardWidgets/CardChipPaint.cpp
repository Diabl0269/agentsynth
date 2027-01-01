// CardChipPaint.cpp -- see CardChipPaint.h.
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Theme/ControlEdge.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

juce::Rectangle<float> cardChipIn(juce::Rectangle<int> bounds) {
    return bounds.toFloat().withSizeKeepingCentre((float)kCardChipSide, (float)kCardChipSide);
}

juce::Colour cardChipInk(const synth::theme::Theme& theme, const ButtonStateEase::Amounts& amounts) {
    const auto& colors = theme.colors;
    return ButtonStateEase::blend(amounts, [&](bool on, bool hot, bool) {
        return on ? colors.bg0 : (hot ? colors.textPrimary : colors.textMuted);
    });
}

void paintCardChipSurface(juce::Graphics& g, const juce::Component& comp, const ButtonStateEase::Amounts& amounts,
                          juce::Rectangle<float> chip, float alpha) {
    const auto& theme = synth::theme::themeOf(comp);
    const auto& colors = theme.colors;
    // While the ring shows, the lit fill steps in from it (focusSteppedFill) and the unlit surface shows as a band
    // between them: the ring is the chip's own edge, so a fill to the edge would hide it.
    const bool stepped = showsFocusFillStep(comp);
    auto surfaceAmounts = amounts;
    if (stepped)
        surfaceAmounts.on = 0.0f;
    // A chip with its own surface, so the icon reads over a picture's curve and grid behind it.
    g.setColour(ButtonStateEase::blend(surfaceAmounts, [&](bool on, bool hot, bool pressed) {
                    return on ? colors.accent : colors.surface.withAlpha(0.92f).brighter(hot || pressed ? 0.12f : 0.0f);
                }).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(chip, kCardChipCorner);
    g.setColour(ButtonStateEase::blend(surfaceAmounts, [&](bool on, bool hot, bool) {
                    const auto own = colors.surface.withAlpha(0.92f).brighter(hot ? 0.12f : 0.0f);
                    return on ? colors.accent : synth::theme::controlEdge(colors, own);
                }).withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(chip.reduced(0.5f), kCardChipCorner - 0.5f, 1.0f);
    if (stepped && amounts.on > 0.0f) {
        const auto fill = focusSteppedFill(comp, theme, chip, chip, amounts.on, kCardChipFillGap);
        const float corner = juce::jmax(1.5f, kCardChipCorner - (chip.getWidth() - fill.getWidth()) * 0.5f);
        g.setColour(colors.accent.withMultipliedAlpha(alpha * amounts.on));
        g.fillRoundedRectangle(fill, corner);
    }
}

void paintCardChipRing(juce::Graphics& g, const juce::Component& comp, juce::Rectangle<float> chip) {
    paintFocusRing(g, chip, comp, kCardChipCorner);
}

void paintCardChipButton(juce::Graphics& g, juce::DrawableButton& button, bool highlighted, bool down) {
    const bool enabled = button.isEnabled();
    const auto amounts = ButtonStateEase::update(button, enabled && (highlighted || down), enabled && down);
    paintCardChipSurface(g, button, amounts, cardChipIn(button.getLocalBounds()), enabled ? 1.0f : 0.5f);
    paintCardChipRing(g, button, cardChipIn(button.getLocalBounds()));
}

std::unique_ptr<juce::Drawable> withViewBoxBounds(const juce::Drawable& icon, float viewBox, float framed) {
    const float side = juce::jmax(viewBox, framed);
    auto frame = std::make_unique<juce::DrawableRectangle>();
    frame->setRectangle(
        juce::Parallelogram<float>(juce::Rectangle<float>(side, side).withCentre({viewBox * 0.5f, viewBox * 0.5f})));
    frame->setFill(juce::FillType(juce::Colours::transparentBlack));
    auto root = std::make_unique<juce::DrawableComposite>();
    root->addChild(icon.createCopy());
    root->addChild(std::move(frame));
    root->resetContentAreaAndBoundingBoxToFitChildren();
    return root;
}

void setCardChipImages(juce::DrawableButton& button, const juce::Drawable& icon, juce::Colour iconTint,
                       const synth::theme::Theme& theme, bool keepsOwnColour) {
    // On a theme whose ring is thick (a light one) the stepped fill is narrower than the glyph's area: the design box
    // is widened so the glyph shrinks to stay inside the fill, at rest too, so it never changes size with focus.
    const float area = (float)kCardChipSide - 2.0f * kCardChipGlyphInset;
    const float inside = (float)kCardChipSide - 2.0f * (focusRingThickness(theme) + kCardChipFillGap);
    const auto base = withViewBoxBounds(icon, 24.0f, 24.0f * juce::jmax(1.0f, area / inside));
    const auto inked = [&](juce::Colour ink) {
        auto copy = base->createCopy();
        if (!keepsOwnColour)
            copy->replaceColour(iconTint, ink);
        return copy;
    };
    const auto& c = theme.colors;
    const auto rest = inked(c.textMuted);
    const auto hot = inked(c.textPrimary);
    const auto disabled = inked(c.textDisabled);
    const auto on = inked(c.bg0);
    button.setImages(rest.get(), hot.get(), hot.get(), disabled.get(), on.get(), on.get(), on.get(), on.get());
}

void paintCardFoldChip(juce::Graphics& g, const juce::Component& themed, juce::Rectangle<float> chip, float openness,
                       float alpha) {
    const ButtonStateEase::Amounts atRest;
    paintCardChipSurface(g, themed, atRest, chip, alpha);
    synth::theme::paintDisclosureChevron(g, chip.withSizeKeepingCentre(kCardFoldArrowSide, kCardFoldArrowSide),
                                         openness,
                                         cardChipInk(synth::theme::themeOf(themed), atRest).withMultipliedAlpha(alpha));
}

juce::Rectangle<int> cardHeaderChipBounds(int cardWidth, int slot, int centreY) {
    constexpr int kStep = 24;
    // 10 px in from the card's edge: the chip's rounded corner clears the roundest theme's card corner (16 px) by
    // kFocusFillGap beside the outline stroke.
    const int centreX = cardWidth - 10 - slot * kStep - kCardChipHitSide / 2;
    return juce::Rectangle<int>(kCardChipComponentSide, kCardChipComponentSide).withCentre({centreX, centreY});
}

} // namespace synth::ui
