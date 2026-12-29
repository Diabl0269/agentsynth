#pragma once

#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

namespace synth::ui {

// The one value slot of an automation lane header: the lane's value at the playhead in the muted text
// colour, or, while the lane has a selected point, that point's value in the accent colour, or, while a
// hand has the lane's knob, the hand's value in the warning colour (it wins over a selected point). They
// are told apart by the accessible name and the tooltip as well as the colour.
// Message thread only. Draws nothing and repaints nothing unless its text or mode changed; the
// colour cross-fade is a time-bounded tween that lands at once under Reduce Motion or off screen.
//
// With `onPress` set, the slot is a button while it shows a selected point's value (not the playhead's, not a hand's):
// a Tab stop with a hover outline and the focus ring, pressed by a click or Return.
class LaneValueReadout
    : public juce::Component
    , public juce::SettableTooltipClient {
public:
    LaneValueReadout();
    ~LaneValueReadout() override;

    /** The parameter's name, used in the accessible name and tooltip. */
    void setParameterName(const juce::String& name);
    /** The value at the playhead; what the slot shows when no point is selected. */
    void setPlayheadText(const juce::String& text);
    /** The selected point's value; an empty optional goes back to the playhead value. */
    void setSelectedText(const std::optional<juce::String>& text);

    /** The value a hand on the knob holds the parameter at; an empty optional when no hand has it. */
    void setHandText(const std::optional<juce::String>& text);

    /** Asked to open the value box for the selection. */
    std::function<void()> onPress;
    bool isButton() const noexcept { return onPress != nullptr && look() == Look::Selected; }

    /** What the slot is showing right now. */
    juce::String getDisplayedText() const { return hand_.value_or(selected_.value_or(playhead_)); }
    bool isShowingHand() const noexcept { return hand_.has_value(); }
    bool isShowingSelectedPoint() const noexcept { return selected_.has_value(); }
    /** 0 = muted, 1 = accent: how far the colour has crossed. */
    float getAccentMixForTest() const noexcept { return mix_; }
    /** The colour the text is drawn in now. */
    juce::Colour getTextColour() const;

    void paint(juce::Graphics& g) override;
    void mouseEnter(const juce::MouseEvent& e) override;
    void mouseExit(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    bool keyPressed(const juce::KeyPress& key) override;
    void focusGained(FocusChangeType) override { repaint(); }
    void focusLost(FocusChangeType) override { repaint(); }
    std::unique_ptr<juce::AccessibilityHandler> createAccessibilityHandler() override;

private:
    void refreshAccessibility();
    void retargetColour();
    void applyMix(float mix, float handMix);
    enum class Look { Playhead, Selected, Hand };
    Look look() const noexcept;
    void refreshButtonState();

    juce::String parameterName_;
    juce::String playhead_;
    std::optional<juce::String> selected_;
    std::optional<juce::String> hand_;
    float mix_ = 0.0f;     // towards the accent colour
    float handMix_ = 0.0f; // and from there towards the warning colour
    bool hovered_ = false;
    bool wasButton_ = false;
    juce::VBlankAnimatorUpdater updater_{this};
    AnimationDriver driver_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LaneValueReadout)
};

} // namespace synth::ui
