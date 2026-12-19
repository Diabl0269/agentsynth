// KeyedLevelsTween.h -- the clip levels flavour of KeyedTween (KeyedTween.h): a clip's fade in, fade out and gain ease
// together from the values drawn now to the ones an undo or redo restores, with the shared 160 ms easeOutCubic. A
// level has no box of its own, so an owner takes the default whole-owner repaint.
#pragma once

#include "UI/Layout/KeyGlide/KeyedTween.h"

namespace synth::ui {

/** Fade in and fade out (beats) and gain (dB) as floats, so differences can be scaled toward zero. */
struct TweenLevels {
    float fadeIn = 0.0f, fadeOut = 0.0f, gainDb = 0.0f;

    bool operator==(const TweenLevels& o) const noexcept {
        return fadeIn == o.fadeIn && fadeOut == o.fadeOut && gainDb == o.gainDb;
    }
    bool operator!=(const TweenLevels& o) const noexcept { return !(*this == o); }
};

template <>
struct TweenMath<TweenLevels> {
    static TweenLevels sub(TweenLevels a, TweenLevels b) {
        return {a.fadeIn - b.fadeIn, a.fadeOut - b.fadeOut, a.gainDb - b.gainDb};
    }
    static TweenLevels add(TweenLevels a, TweenLevels b) {
        return {a.fadeIn + b.fadeIn, a.fadeOut + b.fadeOut, a.gainDb + b.gainDb};
    }
    static TweenLevels scale(TweenLevels a, float f) { return {a.fadeIn * f, a.fadeOut * f, a.gainDb * f}; }
    static juce::Rectangle<float> bounds(TweenLevels) { return {}; }
};

using KeyedLevelsTween = KeyedTween<TweenLevels>;

extern template class KeyedTween<TweenLevels>;

} // namespace synth::ui
