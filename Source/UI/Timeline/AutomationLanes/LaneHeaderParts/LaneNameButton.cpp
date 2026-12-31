// Concern: the lane header's name button -- its paint (a border on hover, the shared accent ring on focus) and its
// keys.
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneNameButton.h"

#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ModNameFit.h"
#include "UI/Layout/NameFade.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

LaneNameButton::LaneNameButton()
    : juce::Button("laneName")
    , fade_(std::make_unique<NameFade>(*this)) {
    setComponentID("laneNameButton");
    setWantsKeyboardFocus(true);
    // The header owns the mouse (a drag from the name reorders the lane), so a click is never this button's own.
    setInterceptsMouseClicks(false, false);
    setMouseClickGrabsKeyboardFocus(false);
    setClickingTogglesState(false);
    // The room the old name held goes back once it has faded out.
    fade_->onLanded = [this] {
        if (onPreferredWidthChanged)
            onPreferredWidthChanged();
    };
}

LaneNameButton::~LaneNameButton() = default;

void LaneNameButton::finishNameFade() { fade_->finish(); }

void LaneNameButton::setName(const juce::String& text) {
    if (fade_->text() == text)
        return;
    const int widthBefore = getPreferredWidth();
    fade_->set(text);
    repaint();
    // The owner sizes this button from its name, so a name that needs another width must reach its layout: the owner's
    // setName call cannot be trusted to remember resized().
    if (onPreferredWidthChanged && getPreferredWidth() != widthBefore)
        onPreferredWidthChanged();
}

void LaneNameButton::setActionText(const juce::String& accessibleName, const juce::String& tooltip) {
    setTitle(accessibleName);
    setTooltip(tooltip);
}

juce::Font LaneNameButton::font() const { return juce::Font(juce::FontOptions(kFontSize, juce::Font::bold)); }

int LaneNameButton::getPreferredWidth() const {
    // While a shorter name replaces a longer one, the room stays the old one's: it must not be cut as it goes.
    const float width = juce::jmax(modTextWidth(font(), fade_->text()), modTextWidth(font(), fade_->leaving()));
    return (int)std::ceil(width) + 2 * kPadding;
}

void LaneNameButton::setHovered(bool hovered) {
    if (hovered_ == hovered)
        return;
    hovered_ = hovered;
    hoverFade_.setShown(hovered);
}

void LaneNameButton::paintButton(juce::Graphics& g, bool, bool) {
    const auto& colours = synth::theme::themeOf(*this).colors;
    const auto bounds = getLocalBounds().toFloat();
    if (hoverFade_.value() > 0.0f) {
        g.setColour(colours.accent.withMultipliedAlpha(hoverFade_.value()));
        g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
    }
    const auto [name, alpha] = fade_->drawn();
    const auto area = getLocalBounds().reduced(kPadding, 0);
    const auto measure = [this](const juce::String& t) { return modTextWidth(font(), t); };
    g.setColour(colours.textPrimary.withMultipliedAlpha(alpha));
    g.setFont(font());
    // A name too wide keeps its trailing number: two modules of a kind stay apart.
    g.drawText(fitModuleName(name, (float)area.getWidth(), measure), area, juce::Justification::centredLeft, true);
    synth::ui::paintFocusRing(g, bounds, *this, 4.0f);
}

// Return presses at once: juce::Button would post its click to the message queue. Every other key (Space, which plays
// and stops, Up/Down, Alt+Up/Down) bubbles on.
bool LaneNameButton::keyPressed(const juce::KeyPress& key) {
    if (key.getModifiers().testFlags(juce::ModifierKeys::allKeyboardModifiers))
        return false;
    if (key.isKeyCode(juce::KeyPress::returnKey)) {
        if (isEnabled() && onClick)
            onClick();
        return true;
    }
    return false;
}

} // namespace synth::ui
