#pragma once

#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** The dashed track around a pitch knob while its Song key switch lands what moves the pitch: it stands where the
 *  modulation ring runs, follows the knob and never takes the pointer. docs/modules/pitch-in-key.md#the-switch. */
class PitchLandingMarks
    : public juce::Component
    , private juce::ComponentListener {
public:
    /** Joins `knob`'s parent, right behind it. */
    explicit PitchLandingMarks(juce::Slider& knob);
    ~PitchLandingMarks() override;

    /** Fades in or out; the first call lands at once. */
    void setShown(bool shown);
    /** 0..1: how strongly the marks are drawn now. */
    float getStrength() const noexcept { return strength_; }
    /** Test seam: lands a running fade. */
    void finishFadeForTest() { fade_.completeForTest(); }

    void paint(juce::Graphics& g) override;

private:
    void componentMovedOrResized(juce::Component&, bool moved, bool resized) override;
    void componentVisibilityChanged(juce::Component&) override;
    void componentBeingDeleted(juce::Component&) override;
    void follow();

    juce::Component::SafePointer<juce::Slider> knob_;
    bool seeded_ = false;
    bool shown_ = false;
    float strength_ = 0.0f;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver fade_;

    JUCE_DECLARE_NON_COPYABLE(PitchLandingMarks)
};

} // namespace synth::ui
