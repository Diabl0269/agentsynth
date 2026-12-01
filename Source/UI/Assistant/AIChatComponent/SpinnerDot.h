#pragma once

#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <juce_animation/juce_animation.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth {

// The AI pane's one busy indicator: a small accent dot that pulses (alpha 0.3 to 1 and back) while something is
// pending, in the input row while a request waits and on a song plan card while its plan updates. The pulse is
// started and stopped by the owner, which holds the VBlankAnimatorUpdater alive for the whole pulse. paint() logs
// nothing.
class SpinnerDot : public juce::Component {
public:
    SpinnerDot() = default;

    /** The pulse half-cycle in ms: 600 at full speed, 600 / loopRate() under Reduced. Under Off the dot is held
     *  steady and startPulse never asks, so the full speed is the answer there. */
    static double halfCycleMs() {
        constexpr double kFullHalfCycleMs = 600.0;
        const double rate = synth::ui::loopRate();
        return rate > 0.0 ? kFullHalfCycleMs / rate : kFullHalfCycleMs;
    }

    void paint(juce::Graphics& g) override {
        using synth::theme::AppLookAndFeel;
        auto* lf = dynamic_cast<AppLookAndFeel*>(&getLookAndFeel());
        const juce::Colour accentColor = (lf != nullptr) ? lf->getTheme().colors.accent : juce::Colours::lightblue;
        g.setColour(accentColor.withAlpha(currentAlpha));
        g.fillEllipse(getLocalBounds().toFloat().reduced(1.0f));
    }

    void startPulse(juce::VBlankAnimatorUpdater& updater) {
        // Animations Off completes a driver at once, which would restart this pulse without end: hold the dot steady
        // instead.
        if (synth::ui::animationsOff()) {
            updaterPtr = nullptr;
            currentAlpha = 1.0f;
            repaint();
            return;
        }
        updaterPtr = &updater;
        pulseAnim.start(
            updater, halfCycleMs(),    // ms per half-cycle
            [](float t) { return t; }, // linear
            [this](float t) {
                // Ping-pong: 0 to 1 on even passes, 1 to 0 on odd passes.
                currentAlpha = pingPongPhase ? juce::jmap(t, 1.0f, 0.3f) : juce::jmap(t, 0.3f, 1.0f);
                repaint();
            },
            [this]() {
                pingPongPhase = !pingPongPhase;
                // Only keep pulsing while shown; the owner hides the dot to stop.
                if (isVisible() && updaterPtr != nullptr)
                    startPulse(*updaterPtr);
            });
    }

    void stopPulse(juce::VBlankAnimatorUpdater& updater) {
        updaterPtr = nullptr;
        pulseAnim.stop(updater);
        currentAlpha = 0.0f;
        repaint();
    }

    /** True while a pulse is running, or held steady under Animations Off (the dot is then drawn solid). */
    bool isPulsing() const { return updaterPtr != nullptr || currentAlpha >= 1.0f; }
    float alphaForTesting() const { return currentAlpha; }

private:
    synth::ui::AnimationDriver pulseAnim;
    juce::VBlankAnimatorUpdater* updaterPtr = nullptr;
    float currentAlpha = 0.3f;
    bool pingPongPhase = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(SpinnerDot)
};

} // namespace synth
