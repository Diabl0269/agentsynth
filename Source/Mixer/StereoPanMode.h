#pragma once

#include <cmath>
#include <juce_core/juce_core.h>

// StereoPanMode.h (docs/mixer/mixer.md#stereo-pan-mode): what a Stereo-shaped ChannelStripModule's "pan" does, chosen
// per strip. Whole (the default) moves the whole stereo sound: the image narrows as the knob turns, and at a hard pan
// both input legs play on that one side, so a wide source sounds the same panned hard left as hard right. Balance
// turns the other leg down only, so a hard pan plays one leg's content (what every stereo strip did before the mode
// existed). A Mono-shaped strip ignores the mode; its pan follows the project's pan law (MixerPanLaw.h). Persisted in
// the strip's trusted extra state as "panMode" ("whole"/"balance"); absent means Whole.

namespace synth {

enum class StereoPanMode { Whole, Balance };

inline juce::String stereoPanModeToString(StereoPanMode mode) {
    return mode == StereoPanMode::Balance ? "balance" : "whole";
}

/** Anything other than the exact "balance" string (absent or garbled included) reads as Whole. */
inline StereoPanMode stereoPanModeFromString(const juce::String& text) {
    return text == "balance" ? StereoPanMode::Balance : StereoPanMode::Whole;
}

/** How much of each input leg reaches each output leg: `leftToLeft` is the left input on the left output, and so on.
 *  The identity passes both legs through unchanged. */
struct StereoPanMatrix {
    float leftToLeft = 1.0f;
    float rightToLeft = 0.0f;
    float leftToRight = 0.0f;
    float rightToRight = 1.0f;
};

/** Where one input leg at `position` (-1 hard left, +1 hard right) lands on the two output legs: constant power
 *  between the ends, and exactly 1/0 at each end so a leg at its own side passes through bit for bit. */
inline void placeStereoPanLeg(float position, float& toLeft, float& toRight) {
    if (position <= -1.0f) {
        toLeft = 1.0f;
        toRight = 0.0f;
        return;
    }
    if (position >= 1.0f) {
        toLeft = 0.0f;
        toRight = 1.0f;
        return;
    }
    const float angle = (position + 1.0f) * juce::MathConstants<float>::halfPi * 0.5f;
    toLeft = std::cos(angle);
    toRight = std::sin(angle);
}

/** Whole mode at `pan`: centre is the identity; turning left moves the right input leg towards the left side (the left
 *  leg stays put), turning right moves the left leg towards the right, so hard left plays both legs on the left at
 *  unity and hard right mirrors it exactly. */
inline StereoPanMatrix wholeSoundPanMatrix(float pan) {
    const float p = juce::jlimit(-1.0f, 1.0f, pan);
    const float leftLegAt = p > 0.0f ? -1.0f + 2.0f * p : -1.0f;
    const float rightLegAt = p < 0.0f ? 1.0f + 2.0f * p : 1.0f;
    StereoPanMatrix m;
    placeStereoPanLeg(leftLegAt, m.leftToLeft, m.leftToRight);
    placeStereoPanLeg(rightLegAt, m.rightToLeft, m.rightToRight);
    return m;
}

} // namespace synth
