#pragma once

// ResponseCurveEase.h -- the response picture's ease when a morph direction is switched (removed, added, undone), which
// changes the whole curve at once: what was drawn blends into the new curve on the time and ease the curve editor uses
// for a restore (KeyedTween), and under Reduce Motion the new curve fades in instead. The target may keep moving under
// the blend. Animations Off and a view off screen land at once. docs/layout/filter-picture.md.

#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

class ResponseCurveEase {
public:
    explicit ResponseCurveEase(juce::Component& view)
        : view_(view)
        , updater_(&view) {}
    ~ResponseCurveEase() { driver_.stop(updater_); }

    /** Eases from `drawn`, what the view shows now, into whatever it plots from here on. */
    void begin(std::vector<float> drawn) {
        driver_.stop(updater_);
        running_ = false;
        if (!FadeVisibility::canAnimateIn(view_.getParentComponent()))
            return;
        from_ = std::move(drawn);
        fade_ = prefersReducedMotion();
        share_ = 0.0f;
        running_ = true;
        driver_.start(
            updater_, fade_ ? control_motion::kReducedMs : KeyedTween<juce::Point<float>>::kMs,
            [fade = fade_](float t) { return fade ? t : easeOutCubic(t); },
            [this](float e) {
                share_ = e;
                view_.repaint();
            },
            [this] {
                running_ = false;
                view_.repaint();
            });
    }

    /** What to draw for the plotted `target`. */
    float shown(int index, float target) const {
        if (!running_ || fade_)
            return target;
        return from_[(size_t)index] + (target - from_[(size_t)index]) * share_;
    }
    /** Below 1 only while a Reduce Motion fade runs. */
    float alpha() const noexcept { return running_ && fade_ ? share_ : 1.0f; }
    bool isRunning() const noexcept { return running_; }
    /** Test seam: advances the ease to `ms` after it began. */
    void stepForTest(double ms) { driver_.stepForTest(ms); }

private:
    juce::Component& view_;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
    std::vector<float> from_;
    float share_ = 1.0f;
    bool fade_ = false, running_ = false;
};

} // namespace synth::ui
