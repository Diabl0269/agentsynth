// CardChipPaint.cpp -- see CardChipPaint.h.
#include "UI/Graph/CardWidgets/CardChipPaint.h"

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

void paintCardChipSurface(juce::Graphics& g, const synth::theme::Theme& theme, const ButtonStateEase::Amounts& amounts,
                          juce::Rectangle<float> chip, float alpha) {
    const auto& colors = theme.colors;
    const auto blend = [&](auto colourFor) { return ButtonStateEase::blend(amounts, colourFor); };
    // A chip with its own surface, so the icon reads over a picture's curve and grid behind it.
    g.setColour(blend([&](bool on, bool hot, bool pressed) {
                    return on ? colors.accent : colors.surface.withAlpha(0.92f).brighter(hot || pressed ? 0.12f : 0.0f);
                }).withMultipliedAlpha(alpha));
    g.fillRoundedRectangle(chip, kCardChipCorner);
    g.setColour(
        blend([&](bool on, bool, bool) { return on ? colors.accent : colors.border; }).withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(chip, kCardChipCorner, 1.0f);
}

void paintCardChipRing(juce::Graphics& g, const juce::Component& comp, juce::Rectangle<float> chip) {
    const auto& theme = synth::theme::themeOf(comp);
    const float reach = kFocusFillGap + focusRingThickness(theme);
    paintFocusRing(g, chip.expanded(reach), comp, kCardChipCorner + reach);
}

void paintCardChipButton(juce::Graphics& g, juce::DrawableButton& button, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(button);
    const bool enabled = button.isEnabled();
    const auto amounts = ButtonStateEase::update(button, enabled && (highlighted || down), enabled && down);
    paintCardChipSurface(g, theme, amounts, cardChipIn(button.getLocalBounds()), enabled ? 1.0f : 0.5f);
    paintCardChipRing(g, button, cardChipIn(button.getLocalBounds()));
}

std::unique_ptr<juce::Drawable> withViewBoxBounds(const juce::Drawable& icon, float viewBox) {
    auto frame = std::make_unique<juce::DrawableRectangle>();
    frame->setRectangle(juce::Parallelogram<float>(juce::Rectangle<float>(0.0f, 0.0f, viewBox, viewBox)));
    frame->setFill(juce::FillType(juce::Colours::transparentBlack));
    auto root = std::make_unique<juce::DrawableComposite>();
    root->addChild(icon.createCopy());
    root->addChild(std::move(frame));
    root->resetContentAreaAndBoundingBoxToFitChildren();
    return root;
}

void setCardChipImages(juce::DrawableButton& button, const juce::Drawable& icon, juce::Colour iconTint,
                       const synth::theme::Theme& theme, bool keepsOwnColour) {
    const auto base = withViewBoxBounds(icon);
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

juce::Rectangle<int> cardHeaderChipBounds(int cardWidth, int slot) {
    constexpr int kStep = 24;
    constexpr int kHeaderCentreY = 14; // the 24 px header runs y = 2 .. 26
    // 10 px in from the card's edge: the chip's rounded corner clears the roundest theme's card corner (16 px) by
    // kFocusFillGap beside the outline stroke.
    const int centreX = cardWidth - 10 - slot * kStep - kCardChipHitSide / 2;
    return juce::Rectangle<int>(kCardChipComponentSide, kCardChipComponentSide).withCentre({centreX, kHeaderCentreY});
}

} // namespace synth::ui
