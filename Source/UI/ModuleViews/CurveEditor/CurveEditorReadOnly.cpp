// CurveEditorReadOnly.cpp -- a curve that is shown but cannot be edited (the blend of a morph map's shapes): it keeps
// its place in the Tab order and its menu, and every try to edit it says why nothing happened. The class is declared in
// CurveEditorComponent.h.
#include "CurveEditorComponent.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/PointEditing/PointEditorKeys.h"

namespace synth::ui {

namespace {
constexpr int kHintHoldMs = 2600;
constexpr float kHintLineHeight = 17.0f;
} // namespace

void CurveEditorComponent::pressReadOnly(const juce::MouseEvent& e) {
    if (e.mods.isPopupMenu()) {
        if (onContextMenu)
            onContextMenu(e, {});
        return;
    }
    showReadOnlyHint();
}

// Every key the shared map gives a point editor is used up here, so Delete on a focused curve never reaches the canvas
// behind it and removes the module. Escape and the keys an editable curve leaves alone still go to the app.
bool CurveEditorComponent::refuseKeyWhenReadOnly(const juce::KeyPress& key) {
    using Kind = PointKeyAction::Kind;
    const auto action = pointKeyAction(key);
    const bool appliesPen = key == juce::KeyPress::returnKey && onPenApply && draw_.getPen().has_value();
    if (!appliesPen && (action.kind == Kind::none || action.kind == Kind::clear))
        return false;
    if (action.kind == Kind::value && action.size != PointKeyAction::Size::normal)
        return false;
    showReadOnlyHint();
    return true;
}

// A later press keeps the hint up for its own full time: only the newest delayed hide acts.
float CurveEditorComponent::getReadOnlyHintAlpha() const noexcept { return hintFade_->value(); }

void CurveEditorComponent::showReadOnlyHint() {
    if (!readOnly_ || readOnlyHint_.isEmpty())
        return;
    hintFade_->setShown(true);
    const int token = ++hintToken_;
    juce::Component::SafePointer<CurveEditorComponent> safe(this);
    juce::Timer::callAfterDelay(kHintHoldMs, [safe, token] {
        if (safe != nullptr && safe->hintToken_ == token)
            safe->hintFade_->setShown(false);
    });
    juce::AccessibilityHandler::postAnnouncement(readOnlyHint_,
                                                 juce::AccessibilityHandler::AnnouncementPriority::medium);
}

void CurveEditorComponent::paintReadOnlyHint(juce::Graphics& g) const {
    const float alpha = hintFade_->value();
    if (alpha <= 0.0f || readOnlyHint_.isEmpty())
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const juce::Font font{juce::FontOptions(13.0f)};
    const auto plot = plotBounds();
    const float room = plot.getWidth() - 32.0f;
    const float oneLine = juce::GlyphArrangement::getStringWidth(font, readOnlyHint_) + 2.0f;
    const int lines = oneLine > room ? 2 : 1;
    const float width = lines == 1 ? oneLine : room;
    const auto pill =
        juce::Rectangle<float>(width + 16.0f, kHintLineHeight * (float)lines + 8.0f).withCentre(plot.getCentre());
    g.setColour(theme.colors.surfaceHi.withMultipliedAlpha(0.95f * alpha));
    g.fillRoundedRectangle(pill, theme.metrics.cornerRadiusSmall);
    g.setColour(theme.colors.border.withMultipliedAlpha(alpha));
    g.drawRoundedRectangle(pill.reduced(0.5f), theme.metrics.cornerRadiusSmall, 1.0f);
    g.setColour(theme.colors.textPrimary.withMultipliedAlpha(alpha));
    g.setFont(font);
    g.drawFittedText(readOnlyHint_, pill.reduced(8.0f, 4.0f).toNearestInt(), juce::Justification::centred, lines, 1.0f);
}

} // namespace synth::ui
