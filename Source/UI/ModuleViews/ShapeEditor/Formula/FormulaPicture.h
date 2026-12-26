#pragma once

// FormulaPicture.h -- the formula box's live picture: one curve from x = -1 to 1, value -1 at the bottom and 1 at the
// top. A new curve eases in from the one on screen; it costs nothing at rest.
#include "UI/Layout/UIAnimation.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth::ui {

class FormulaPicture : public juce::Component {
public:
    static constexpr int kSamples = 269;
    static constexpr double kEaseMs = 160.0;

    FormulaPicture();

    /** Eases to `values` (kSamples of them, -1 to 1); at once when motion is off or the picture is not on screen yet.
     */
    void setCurve(std::vector<float> values);
    /** The curve as drawn now, part-way through an ease included. */
    const std::vector<float>& getDrawnCurve() const noexcept { return drawn_; }
    const std::vector<float>& getTargetCurve() const noexcept { return target_; }

    /** Moves a running ease to `ms` after its start. */
    void stepEaseForTest(double ms) { ease_.stepForTest(ms); }

    void paint(juce::Graphics& g) override;

private:
    std::vector<float> from_, target_, drawn_;
    std::optional<juce::VBlankAnimatorUpdater> vblank_;
    AnimationDriver ease_;
};

} // namespace synth::ui
