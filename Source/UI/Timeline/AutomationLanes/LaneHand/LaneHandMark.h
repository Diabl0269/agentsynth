#pragma once

#include "Timeline/HandOnLane.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class AutomationLaneEditor;

// The dashed line across an automation lane at the height of the hand that has its knob. A child of the lane's editor
// that only draws: clicks and screen readers go past it. The lane header says the same in words.
class LaneHandLine : public juce::Component {
public:
    LaneHandLine();
    /** Puts the line on `editor` at the hand's `value`, `amount` (0..1) strong; 0 hides it. */
    void place(AutomationLaneEditor* editor, double value, float amount);
    void paint(juce::Graphics& g) override;

    float getAmountForTest() const noexcept { return amount_; }
    /** The line's height in the editor's own coordinates. */
    float getLineYForTest() const noexcept { return (float)getY() + lineY_; }

private:
    static constexpr int kStripHeight = 5;
    float amount_ = 0.0f;
    float lineY_ = 0.0f; // inside this strip
};

// How strongly a lane shows that a hand has its knob: 0 not at all, 1 fully. It rises over the shared fade-in time when
// the hand lands, follows the sound's own glide back down, and switches at once under Reduce Motion or off screen.
// Holds no timer: update() is called on the playhead's frames with the recorder's state. Message thread.
class LaneHandMark {
public:
    /** `owner` (the lane header) is where the fade's frames come from; it must outlive this. */
    explicit LaneHandMark(juce::Component& owner);
    ~LaneHandMark();

    void update(const synth::HandOnLane& hand, AutomationLaneEditor* editor);

    /** Strength of the hand icon and the dashed line. */
    float amount() const noexcept { return amount_; }
    synth::HandOnLane::Phase phase() const noexcept { return hand_.phase; }
    /** Called whenever amount() moved between two update() calls (a fade's own frame). */
    std::function<void()> onFrame;

    LaneHandLine& getLineForTest() noexcept { return line_; }
    /** Steps the fade in flight by hand (t in 0..1; 1 lands it). */
    void stepForTest(float t);

private:
    void fadeTo(float target);
    void frame(float t);
    void placeLine();

    juce::Component& owner_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    synth::HandOnLane hand_;
    juce::Component::SafePointer<juce::Component> editor_;
    LaneHandLine line_;
    float amount_ = 0.0f;
    float from_ = 0.0f;
    float target_ = 0.0f;
    float glideFrom_ = 1.0f; // amount_ as the glide back began
    bool landed_ = false;    // the hand went by a glide that ended, so the lane has the knob back

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(LaneHandMark)
};

} // namespace synth::ui
