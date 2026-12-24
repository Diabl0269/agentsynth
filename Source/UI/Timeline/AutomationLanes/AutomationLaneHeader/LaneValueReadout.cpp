// Concern: the lane header's value slot -- which value it shows, its colour cross-fade and its accessible text.
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/LaneValueReadout.h"

#include "UI/Layout/FadeVisibility.h"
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
        setTooltip("Value at the playhead");
        break;
    case Look::Selected:
        setTitle(name + " selected point value");
        setTooltip("Value of the selected point");
        break;
    case Look::Hand:
        setTitle(name + " value from your hand");
        setTooltip("Your hand's value. The lane takes over again shortly after you let go");
        break;
    }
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
}

} // namespace synth::ui
