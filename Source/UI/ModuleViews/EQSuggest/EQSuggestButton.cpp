#include "EQSuggestButton.h"
#include "EQSuggestMeasure.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/Theme.h"

namespace synth::ui {

namespace {
constexpr int kPadX = 10;
constexpr int kIconWidth = 14;
constexpr int kIconGap = 6;
constexpr double kFadeMs = 130.0;
constexpr const char* kTip = "Listen for 8 seconds, then offer a few bands that even out this sound";

juce::String suggestButtonText(EQSuggestState state, double heardSeconds) {
    if (state == EQSuggestState::Listening)
        return "Listening, " + juce::String((int)heardSeconds) + " s";
    return state == EQSuggestState::Waiting ? "Waiting for sound" : "Suggest";
}

juce::Font buttonFont() { return synth::theme::AppLookAndFeel::uiFont(12.0f); }

// A curve lifted off a dashed line.
juce::Path suggestIcon(juce::Rectangle<float> area) {
    juce::Path icon;
    icon.startNewSubPath(1.0f, 9.5f);
    icon.lineTo(3.0f, 9.5f);
    icon.startNewSubPath(4.5f, 9.0f);
    icon.cubicTo(5.5f, 8.0f, 5.7f, 5.0f, 6.0f, 4.0f);
    icon.startNewSubPath(8.0f, 3.5f);
    icon.cubicTo(8.5f, 5.0f, 8.5f, 8.0f, 9.5f, 9.0f);
    icon.startNewSubPath(11.0f, 9.5f);
    icon.lineTo(13.0f, 9.5f);
    icon.startNewSubPath(5.8f, 1.5f);
    icon.lineTo(8.2f, 1.5f);
    icon.applyTransform(juce::AffineTransform::translation(area.getX(), area.getCentreY() - 5.5f));
    return icon;
}

bool moveTo(float& value, float target, float step) {
    if (value == target)
        return false;
    value = value < target ? juce::jmin(target, value + step) : juce::jmax(target, value - step);
    return true;
}
} // namespace

EQSuggestButton::EQSuggestButton()
    : juce::Button("Suggest") {
    setComponentID("eqSuggest");
    setWantsKeyboardFocus(true);
    setTooltip(kTip);
    setDescription("Offers a few bands that even out this sound");
    setButtonText(suggestButtonText(EQSuggestState::Idle, 0.0));
    setTitle("Suggest");
}

int EQSuggestButton::idealWidth() {
    const auto widest = juce::jmax(
        juce::GlyphArrangement::getStringWidth(buttonFont(), suggestButtonText(EQSuggestState::Waiting, 0.0)),
        juce::GlyphArrangement::getStringWidth(buttonFont(), suggestButtonText(EQSuggestState::Listening, 8.0)));
    return 2 * kPadX + kIconWidth + kIconGap + (int)std::ceil(widest) + 1;
}

int EQSuggestButton::compactWidth() { return 2 * kPadX + kIconWidth; }

void EQSuggestButton::setCompact(bool compact) {
    if (compact == compact_)
        return;
    compact_ = compact;
    repaint();
}

void EQSuggestButton::show(EQSuggestState state, double heardSeconds) {
    const auto text = suggestButtonText(state, heardSeconds);
    if (state != state_) {
        leavingText_ = getButtonText();
        words_ = 0.0f;
        state_ = state;
        setToggleState(state == EQSuggestState::Showing, juce::dontSendNotification);
        setTitle(state == EQSuggestState::Showing
                     ? juce::String("Suggest, showing a suggestion")
                     : suggestButtonText(state, 0.0).upToFirstOccurrenceOf(",", false, false));
    }
    const bool counting = state == EQSuggestState::Listening || state == EQSuggestState::Waiting;
    fillTarget_ = counting ? (float)(heardSeconds / EQSuggestMeasure::kWantedSeconds) : 0.0f;
    if (text != getButtonText()) {
        setButtonText(text);
        repaint();
    }
}

bool EQSuggestButton::setBlocked(const juce::String& why) {
    if (why == blocked_)
        return false;
    blocked_ = why;
    setTooltip(why.isEmpty() ? juce::String(kTip) : why);
    return true;
}

// While it listens or shows its answer, the hint line says more than the tooltip could, which would cover the seconds.
// Compact, the words are nowhere else, so it says them.
juce::String EQSuggestButton::getTooltip() {
    if (state_ == EQSuggestState::Idle)
        return juce::Button::getTooltip();
    return compact_ ? getButtonText() : juce::String();
}

bool EQSuggestButton::step(double dtMs, bool animate) {
    const float move = animate ? (float)(dtMs / kFadeMs) : 1.0f;
    bool changed = moveTo(words_, 1.0f, move);
    changed = moveTo(fill_, fillTarget_, move) || changed;
    changed = moveTo(waiting_, state_ == EQSuggestState::Waiting ? 1.0f : 0.0f, move) || changed;
    changed = moveTo(dim_, blocked_.isEmpty() ? 0.0f : 1.0f, move) || changed;
    if (changed)
        repaint();
    return changed;
}

void EQSuggestButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    const auto ease = ButtonStateEase::update(*this, highlighted, down);
    const auto whole = getLocalBounds().toFloat();
    // Lit, the edge is the accent too, so it steps in and leaves the focus ring a band of its own.
    const auto box = focusSteppedFill(*this, theme, whole.reduced(0.5f), whole, ease.on);
    const float corner = juce::jmin(7.0f, theme.metrics.cornerRadius);
    g.setColour(colors.surfaceHi);
    g.fillRoundedRectangle(box, corner);
    if (fill_ > 0.0f) {
        juce::Graphics::ScopedSaveState state(g);
        juce::Path clip;
        clip.addRoundedRectangle(box, corner);
        g.reduceClipRegion(clip);
        g.setColour(colors.accent.withAlpha(0.32f));
        g.fillRect(box.withWidth(box.getWidth() * fill_));
    }
    g.setColour(colors.accent.withAlpha(0.14f * ease.on));
    g.fillRoundedRectangle(box, corner);
    g.setColour(colors.textPrimary.withAlpha(0.06f * ease.hover + 0.06f * ease.press));
    g.fillRoundedRectangle(box, corner);

    g.setColour(synth::theme::controlEdge(colors, colors.surfaceHi)
                    .interpolatedWith(colors.accent, ease.on)
                    .withMultipliedAlpha(1.0f - waiting_));
    g.drawRoundedRectangle(box, corner, 1.0f);
    if (waiting_ > 0.0f) {
        juce::Path outline, dashes;
        outline.addRoundedRectangle(box, corner);
        const float dash[] = {4.0f, 3.0f};
        juce::PathStrokeType(1.0f).createDashedStroke(dashes, outline, dash, 2);
        g.setColour(colors.textMuted.withMultipliedAlpha(waiting_));
        g.fillPath(dashes);
    }

    const float ink = isEnabled() ? 1.0f - 0.55f * dim_ : 0.45f;
    auto area = getLocalBounds().reduced(kPadX, 0);
    g.setColour(colors.textPrimary.withMultipliedAlpha(ink));
    g.strokePath(suggestIcon(area.removeFromLeft(kIconWidth).toFloat()), juce::PathStrokeType(1.3f));
    area.removeFromLeft(kIconGap);
    if (compact_) {
        paintFocusRing(g, getLocalBounds().toFloat(), *this, corner);
        return;
    }
    g.setFont(buttonFont());
    const auto draw = [&](const juce::String& text, float alpha) {
        if (alpha <= 0.0f)
            return;
        g.setColour(colors.textPrimary.withMultipliedAlpha(ink * alpha));
        g.drawText(text, area, juce::Justification::centredLeft, true);
    };
    draw(leavingText_, 1.0f - words_);
    draw(getButtonText(), words_);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, corner);
}

} // namespace synth::ui
