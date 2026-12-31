#pragma once

#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"

#include <juce_gui_basics/juce_gui_basics.h>

// A name that changes on screen: the old text fades out, then the new one fades in, so the two are never drawn over
// each other (docs/layout/animation.md). It lands at once off screen, under Reduce Motion and with Animations off.
namespace synth::ui {

inline constexpr double kNameFadeOutMs = 60.0;
inline constexpr double kNameFadeInMs = 100.0;

/** What to draw `elapsedMs` into a change: whether it is still the old text, and at what strength. */
struct NameFadeFrame {
    bool old = false;
    float alpha = 1.0f;
};

inline NameFadeFrame nameFadeFrame(double elapsedMs) {
    if (elapsedMs < kNameFadeOutMs)
        return {true, 1.0f - easeOutCubic((float)juce::jmax(0.0, elapsedMs / kNameFadeOutMs))};
    return {false, easeOutCubic((float)juce::jmin(1.0, (elapsedMs - kNameFadeOutMs) / kNameFadeInMs))};
}

class NameFade {
public:
    explicit NameFade(juce::Component& host)
        : host_(host)
        , updater_(&host) {}

    const juce::String& text() const noexcept { return text_; }
    /** The text fading away while a change runs, else empty: its host keeps the room it needs until it has gone. */
    juce::String leaving() const { return driver_.isRunning() ? old_ : juce::String(); }
    /** Runs when a change has landed, by itself or by finish(). */
    std::function<void()> onLanded;

    void set(const juce::String& text) {
        if (text == text_)
            return;
        const bool animate = text_.isNotEmpty() && host_.isShowing() && !prefersReducedMotion() && !animationsOff();
        startFrom(text_, text, animate);
    }

    /** Fades from `old`, a text another component showed for the same thing, into the text set here. */
    void fadeFrom(const juce::String& old) {
        if (old != text_ && !prefersReducedMotion() && !animationsOff())
            startFrom(old, text_, true);
    }

    void finish() {
        driver_.stop(updater_);
        elapsed_ = kNameFadeOutMs + kNameFadeInMs;
        host_.repaint();
        if (onLanded)
            onLanded();
    }

    /** The text to draw now and its strength. */
    std::pair<juce::String, float> drawn() const {
        if (!driver_.isRunning())
            return {text_, 1.0f};
        const auto frame = nameFadeFrame(elapsed_);
        return {frame.old ? old_ : text_, frame.alpha};
    }

private:
    void startFrom(const juce::String& old, const juce::String& text, bool animate) {
        old_ = old;
        text_ = text;
        driver_.stop(updater_);
        elapsed_ = animate ? 0.0 : kNameFadeOutMs + kNameFadeInMs;
        if (animate)
            driver_.start(
                updater_, kNameFadeOutMs + kNameFadeInMs, [](float t) { return t; },
                [this](float t) {
                    elapsed_ = (double)t * (kNameFadeOutMs + kNameFadeInMs);
                    host_.repaint();
                },
                [this] {
                    driver_.stop(updater_);
                    if (onLanded)
                        onLanded();
                });
        host_.repaint();
    }

    juce::Component& host_;
    juce::String text_, old_;
    double elapsed_ = kNameFadeOutMs + kNameFadeInMs;
    juce::VBlankAnimatorUpdater updater_;
    AnimationDriver driver_;
};

} // namespace synth::ui
