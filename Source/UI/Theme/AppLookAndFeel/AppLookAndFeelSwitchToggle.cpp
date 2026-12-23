#include "AppLookAndFeel.h"
#include "TickToggleMetrics.h"
#include "UI/Layout/ButtonStateEase.h"
#include "UI/Layout/FocusRing.h"
#include "UI/Layout/SwitchGlide.h"
#include "UI/Theme/ReadableText.h"
#include "UI/Timeline/TrackColour.h"

namespace synth::theme {

// Concern: a toggle button drawn as an on/off switch (kSwitchToggleProperty). The pill and knob are SwitchGlide's, the
// one switch the app draws; the knob's position is the button's own eased "on" amount (ButtonStateEase: 110 ms in, 90
// ms out, shorter under Reduce Motion, none under Animations Off). `focusRingOnly` is as in paintTickToggle.
void AppLookAndFeel::paintSwitchToggle(juce::Graphics& g, juce::ToggleButton& button,
                                       bool shouldDrawButtonAsHighlighted, bool keyboardFocused, bool focusRingOnly) {
    using synth::ui::SwitchGlide;
    const auto& c = theme.colors;

    constexpr float kRingGap = 1.0f;
    const float ringExtent = kRingGap + synth::ui::focusRingThickness(theme);
    const juce::Rectangle<float> pill((float)synth::ui::kTickToggleBoxInset,
                                      ((float)button.getHeight() - (float)SwitchGlide::kHeight) * 0.5f,
                                      (float)SwitchGlide::kWidth, (float)SwitchGlide::kHeight);
    const float radius = pill.getHeight() * 0.5f;
    if (focusRingOnly) {
        if (keyboardFocused)
            synth::ui::paintFocusRingAlways(g, pill.expanded(ringExtent), button, radius + ringExtent);
        return;
    }

    const auto amounts = synth::ui::ButtonStateEase::update(button, shouldDrawButtonAsHighlighted, false);
    // The switch is a mark on the Settings window's background, held to the tick box's 3:1 in both states.
    const auto backdrop = button.findColour(juce::ResizableWindow::backgroundColourId).withAlpha(1.0f);
    const auto minContrast = (float)synth::ui::kTickToggleMinContrast;
    const SwitchGlide::Colours colours{
        synth::ui::readableOn(button.findColour(juce::ToggleButton::tickColourId), backdrop, minContrast),
        synth::ui::readableOn(button.findColour(juce::ToggleButton::tickDisabledColourId), backdrop, minContrast),
        c.bg0};
    SwitchGlide::paintAt(g, pill, colours, amounts.on);

    if (button.getButtonText().isNotEmpty()) {
        g.setColour(
            button.findColour(juce::ToggleButton::textColourId).withMultipliedAlpha(0.9f + 0.1f * amounts.hover));
        g.setFont(juce::Font(juce::FontOptions(theme.type.label + 2.0f)));
        g.drawFittedText(button.getButtonText(), button.getLocalBounds().withTrimmedLeft(synth::ui::kSwitchToggleTextX),
                         juce::Justification::centredLeft, 1);
    }

    if (keyboardFocused) {
        g.setColour(c.bg0);
        g.drawRoundedRectangle(pill.expanded(kRingGap * 0.5f), radius + kRingGap * 0.5f, kRingGap);
        synth::ui::paintFocusRingAlways(g, pill.expanded(ringExtent), button, radius + ringExtent);
    }
}

} // namespace synth::theme
