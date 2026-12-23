#pragma once

// HeightGlide.h -- a whole-pixel height that eases to a new target (a Knowledge row opening its editor, a note field
// growing a line, a row showing more lines after an edit). The owner reads `value()` in its layout and lays out again
// from `onFrame`. Lands at once when the owner is not on screen or Animations is Off; 150 ms ease-out (80 ms under
// Reduce Motion). docs/layout/animation.md.
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

class HeightGlide {
public:
    static constexpr double kMs = 150.0;

    explicit HeightGlide(juce::Component& owner)
        : owner_(owner)
        , updater_(&owner) {}
    ~HeightGlide() { driver_.stop(); }
    HeightGlide(const HeightGlide&) = delete;
    HeightGlide& operator=(const HeightGlide&) = delete;

    /** Called on every frame of a glide and when a height lands. */
    std::function<void()> onFrame;

    int value() const noexcept { return juce::roundToInt(value_); }
    int target() const noexcept { return target_; }
    bool isGliding() const noexcept { return driver_.isRunning(); }

    /** Lands on `height` at once. */
    void snapTo(int height) {
        driver_.stop();
        target_ = height;
        value_ = (float)height;
        if (onFrame)
            onFrame();
    }

    /** Eases to `height` from where it is now (a reversal mid-glide starts from the current value). */
    void glideTo(int height) {
        if (height == target_)
            return;
        target_ = height;
        if (!FadeVisibility::canAnimateIn(&owner_)) {
            snapTo(height);
            return;
        }
        const float from = value_;
        const float to = (float)height;
        driver_.start(
            updater_, motionMs(kMs, 80.0), easeOutCubic,
            [this, from, to](float t) {
                value_ = from + (to - from) * t;
                if (onFrame)
                    onFrame();
            },
            [this, to] {
                value_ = to;
                if (onFrame)
                    onFrame();
            });
    }

    /** Test seam: lands a running glide, standing in for the frames an off-screen component never gets. */
    void finishForTest() {
        if (driver_.isRunning())
            driver_.completeForTest();
    }
    /** Test seam: where the glide is `ms` after it began. */
    void stepForTest(double ms) { driver_.stepForTest(ms); }

private:
    juce::Component& owner_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    float value_ = 0.0f;
    int target_ = 0;
};

} // namespace synth::ui
