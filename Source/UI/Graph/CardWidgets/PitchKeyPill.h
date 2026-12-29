#pragma once

#include "Modules/PitchKey/PitchKeySwitch.h"
#include "UI/Layout/KeyPicker/FollowKeyPicker.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <memory>
#include <optional>

namespace synth::ui {

class PitchLandingMarks; // PitchLandingMarks.h

/** The Song key switch beside a pitch control's name: a small pill that turns it on, and, while it is on, an arrow in
 *  the pill that opens the key picker. It reads "Song key" while following, "Own key" with a key of its own and "No
 *  key" (an outline only) when it is on and there is no key to land on. docs/modules/pitch-in-key.md#the-switch. */
class PitchKeyPill : public juce::Component {
public:
    static constexpr int kSwitchWidth = 54;
    static constexpr int kArrowWidth = 18;
    static constexpr int kWidth = kSwitchWidth + kArrowWidth; ///< Its room, on or off: the pill grows inside it.
    static constexpr int kHeight = 18;

    /** `pitchKey` must outlive this. */
    explicit PitchKeyPill(PitchKeySwitch& pitchKey);
    ~PitchKeyPill() override;

    juce::ToggleButton& getSwitch() noexcept;
    juce::Button& getArrow() noexcept;
    FollowKeyPicker& getPicker() noexcept { return picker_; }

    /** Where the pill stands in a wider box: 0 its left end, 1 its right end. */
    void setAnchor(float anchor);
    /** Draws the landing marks (PitchLandingMarks) round `knob` while there is a key to land on. */
    void markLandingsOn(juce::Slider& knob);
    PitchLandingMarks* getMarks() const noexcept { return marks_.get(); }
    /** Runs `edit` as one undo step; unset = the edit runs unrecorded. */
    std::function<void(const std::function<void()>& edit)> recordEdit;

    /** Message thread: shows the module's state against the project's `songKey` (the card's 15 Hz poll). The first call
     *  never animates. */
    void refresh(const std::optional<MusicalScale>& songKey);
    /** Message thread: the key movement lands on now; inactive while off, without a key or
     *  while the module has no note to keep in one (PitchKeySwitch::idleReason). */
    PitchKey landingKey() const;
    /** What the pill reads now. */
    const juce::String& getWord() const noexcept { return word_; }
    /** The drawn pill, in this component. */
    juce::Rectangle<int> getPillBounds() const;
    /** 0..1: how far the arrow has come in, and how far the pill has filled. */
    float getReveal() const noexcept { return now_.reveal; }
    float getFill() const noexcept { return now_.fill; }
    /** Test seam: lands a running motion. */
    void finishMotionForTest() { motion_.completeForTest(); }

    void paint(juce::Graphics& g) override;
    void resized() override;
    bool hitTest(int x, int y) override;

private:
    class Switch;
    class Arrow;
    struct Look {
        float reveal = 0.0f;
        float fill = 0.0f;
    };

    void edit(const std::function<void()>& change);
    void moveTo(Look target);
    void setLook(Look look);

    PitchKeySwitch& pitchKey_;
    std::unique_ptr<Switch> switch_;
    std::unique_ptr<Arrow> arrow_;
    std::unique_ptr<PitchLandingMarks> marks_;
    FollowKeyPicker picker_;
    std::optional<MusicalScale> songKey_;
    juce::String word_{"Song key"};
    float anchor_ = 0.0f;
    bool seeded_ = false;
    Look now_, target_;
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver motion_;

    JUCE_DECLARE_NON_COPYABLE(PitchKeyPill)
};

} // namespace synth::ui
