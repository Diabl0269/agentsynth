// Concern: RoutingComboButton -- painting and focus behaviour.
#include "TimelineRoutingPaneControls.h"

#include "UI/Graph/FamilyIcon.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

RoutingComboButton::RoutingComboButton(const juce::String& name)
    : juce::Button(name)
    , familyIcon_(std::make_unique<FamilyIcon>()) {
    // A keyboard stop of the routing pane, but a click must never move keyboard focus off the panel's focus root.
    setWantsKeyboardFocus(true);
    setMouseClickGrabsKeyboardFocus(false);
    setMouseCursor(juce::MouseCursor::PointingHandCursor);
}

RoutingComboButton::~RoutingComboButton() = default;

std::optional<ModuleCategory> RoutingComboButton::getFamilyIcon() const noexcept { return familyIcon_->get(); }

void RoutingComboButton::setWarning(bool warning) {
    if (warning_ == warning)
        return;
    warning_ = warning;
    warningFade_.setShown(warning);
}

void RoutingComboButton::setMuted(bool muted) {
    if (muted_ == muted)
        return;
    muted_ = muted;
    repaint();
}

void RoutingComboButton::setFamilyIcon(std::optional<ModuleCategory> family) {
    if (familyIcon_->get() == family)
        return;
    familyIcon_->set(family);
    repaint();
}

void RoutingComboButton::lookAndFeelChanged() {
    juce::Button::lookAndFeelChanged();
    familyIcon_->themeChanged();
}

void RoutingComboButton::paintButton(juce::Graphics& g, bool highlighted, bool down) {
    const auto& theme = synth::theme::themeOf(*this);
    const auto& colors = theme.colors;
    synth::theme::ChipState state;
    state.hovered = highlighted;
    state.down = down;
    state.warning = warningFade_.value();
    synth::theme::paintChip(g, getLocalBounds().toFloat(), theme, state);

    auto area = getLocalBounds().reduced(7, 0);
    const auto chevron = area.removeFromRight(10).toFloat();
    synth::theme::paintComboChevron(g, chevron.getCentre(), colors.textMuted);

    area.removeFromRight(4);
    if (familyIcon_->isSet()) {
        familyIcon_->paint(g, *this, area.removeFromLeft(14).toFloat());
        area.removeFromLeft(6);
    }
    g.setColour(
        (muted_ ? colors.textMuted : colors.textPrimary).interpolatedWith(colors.warning, warningFade_.value()));
    g.setFont(juce::Font(juce::FontOptions(12.0f)));
    g.drawText(getButtonText(), area, juce::Justification::centredLeft, true);
    paintFocusRing(g, getLocalBounds().toFloat(), *this, theme.metrics.cornerRadiusSmall);
}

} // namespace synth::ui
