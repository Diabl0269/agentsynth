// Concern: the lane header's value slot -- which value it shows, its colour cross-fade and its accessible text.
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/LaneValueReadout.h"

#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneControls.h"

namespace synth::ui {

namespace {
constexpr float kFontSize = 10.0f;
constexpr double kFadeMs = 130.0;

struct ReadoutColours {
    juce::Colour muted;
    juce::Colour accent;
    juce::Colour hand;
};

ReadoutColours coloursFor(const juce::Component& c) {
    const auto& theme = synth::theme::themeOf(c);
    return {theme.colors.textMuted, theme.colors.accent, laneHandColour(theme)};
}
} // namespace

LaneValueReadout::LaneValueReadout() {
    setComponentID("automationLaneValueReadout");
    setAccessible(true);
    setMouseClickGrabsKeyboardFocus(false); // the value box takes the focus, a plain click keeps it where it was
    refreshAccessibility();
}

LaneValueReadout::~LaneValueReadout() { driver_.stop(updater_); }

void LaneValueReadout::setParameterName(const juce::String& name) {
    if (name == parameterName_)
        return;
    parameterName_ = name;
    refreshAccessibility();
}

void LaneValueReadout::setPlayheadText(const juce::String& text) {
    if (text == playhead_)
        return;
    playhead_ = text;
    refreshAccessibility();
    if (look() == Look::Playhead)
        repaint();
}

LaneValueReadout::Look LaneValueReadout::look() const noexcept {
    return hand_.has_value() ? Look::Hand : (selected_.has_value() ? Look::Selected : Look::Playhead);
}

void LaneValueReadout::setHandText(const std::optional<juce::String>& text) {
    if (text == hand_)
        return;
    const auto was = look();
    hand_ = text;
    refreshAccessibility();
    refreshButtonState();
    if (look() != was)
        retargetColour();
    repaint();
}

// A selection that clears and returns within one message (a point move re-announces it) leaves the
// fade where it was and costs nothing: nothing below runs when the value and mode are unchanged.
void LaneValueReadout::setSelectedText(const std::optional<juce::String>& text) {
    if (text == selected_)
        return;
    const auto was = look();
    selected_ = text;
    refreshAccessibility();
    refreshButtonState();
    if (look() != was)
        retargetColour();
    repaint();
}

void LaneValueReadout::refreshAccessibility() {
    const auto name = parameterName_.isEmpty() ? juce::String("Lane") : parameterName_;
    setDescription(getDisplayedText());
    switch (look()) {
    case Look::Playhead:
        setTitle(name + " value at playhead");
        setTooltip("Select a point to type its value");
        break;
    case Look::Selected:
        setTitle(name + " selected point value");
        setTooltip(juce::String::fromUTF8("Value of the selected point. Click or press \xe2\x86\xa9 to type it"));
        break;
    case Look::Hand:
        setTitle(name + " value from your hand");
        setTooltip("Your hand's value. The lane takes over again shortly after you let go");
        break;
    }
}

void LaneValueReadout::refreshButtonState() {
    const bool button = isButton();
    if (button == wasButton_)
        return;
    wasButton_ = button;
    // A slot that stops being a button while focused hands the focus back to its row.
    if (!button && hasKeyboardFocus(false))
        if (auto* row = getParentComponent())
            row->grabKeyboardFocus();
    setWantsKeyboardFocus(button);
    setMouseCursor(button ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    invalidateAccessibilityHandler();
    repaint();
}

std::unique_ptr<juce::AccessibilityHandler> LaneValueReadout::createAccessibilityHandler() {
    if (!isButton())
        return std::make_unique<juce::AccessibilityHandler>(*this, juce::AccessibilityRole::staticText);
    return std::make_unique<juce::AccessibilityHandler>(
        *this, juce::AccessibilityRole::button,
        juce::AccessibilityActions().addAction(juce::AccessibilityActionType::press, [this] {
            if (onPress)
                onPress();
        }));
}

void LaneValueReadout::mouseEnter(const juce::MouseEvent&) {
    hovered_ = true;
    repaint();
}

void LaneValueReadout::mouseExit(const juce::MouseEvent&) {
    hovered_ = false;
    repaint();
}

void LaneValueReadout::mouseUp(const juce::MouseEvent& e) {
    if (isButton() && !e.mods.isPopupMenu() && getLocalBounds().contains(e.getPosition()) &&
        !e.mouseWasDraggedSinceMouseDown())
        onPress();
}

bool LaneValueReadout::keyPressed(const juce::KeyPress& key) {
    // Return only: Space stays the transport.
    if (key != juce::KeyPress::returnKey || !isButton())
        return false;
    onPress();
    return true;
}

// Starts from the colour the slot is showing now, so a reversal mid-fade turns around instead of jumping.
void LaneValueReadout::retargetColour() {
    const float target = selected_.has_value() ? 1.0f : 0.0f;
    const float handTarget = hand_.has_value() ? 1.0f : 0.0f;
    if (!isShowing() || prefersReducedMotion()) {
        driver_.stop(updater_);
        applyMix(target, handTarget);
        return;
    }
    const float from = mix_;
    const float handFrom = handMix_;
    driver_.start(
        updater_, handTarget > handFrom ? FadeVisibility::kFadeInMs : kFadeMs, easeOutCubic,
        [this, from, target, handFrom, handTarget](float t) {
            applyMix(from + (target - from) * t, handFrom + (handTarget - handFrom) * t);
        },
        [this, target, handTarget] { applyMix(target, handTarget); });
}

void LaneValueReadout::applyMix(float mix, float handMix) {
    mix_ = mix;
    handMix_ = handMix;
    repaint();
}

juce::Colour LaneValueReadout::getTextColour() const {
    const auto colours = coloursFor(*this);
    return colours.muted.interpolatedWith(colours.accent, mix_).interpolatedWith(colours.hand, handMix_);
}

void LaneValueReadout::paint(juce::Graphics& g) {
    g.setColour(getTextColour());
    g.setFont(juce::Font(juce::FontOptions(juce::Font::getDefaultMonospacedFontName(), kFontSize, juce::Font::plain)));
    g.drawText(getDisplayedText(), getLocalBounds(), juce::Justification::centredRight, true);
    if (hovered_ && isButton()) {
        g.setColour(synth::theme::themeOf(*this).colors.accent);
        g.drawRoundedRectangle(getLocalBounds().toFloat().reduced(0.5f), 3.0f, 1.0f);
    }
    paintFocusRing(g, getLocalBounds().toFloat(), *this, 3.0f);
}

} // namespace synth::ui
