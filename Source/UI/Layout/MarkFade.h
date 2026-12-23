#pragma once

// MarkFade: the numbers a small mark or label uses to fade in, fade out or cross-fade when what it shows changes
// (the Drum Kit pad marks and the Sound row's text). One linear progress `t` (0 to 1) drives every part: a part that
// rises follows `t`, a part that falls leaves faster (110 of the 160 ms), so a cross-fade never shows both at full
// strength. Under Reduce Motion both follow `t` over 80 ms; with Animations Off the caller never animates.
// docs/layout/animation.md#fading-things-in-and-out, docs/modules/drum-kit.md#pad-marks-and-sound-text.

#include <algorithm>

namespace synth::ui::markfade {

constexpr double kInMs = 160.0;
constexpr double kOutMs = 110.0;
constexpr double kReducedMs = 80.0;

/** How long the whole fade runs. */
inline double durationMs(bool reducedMotion) { return reducedMotion ? kReducedMs : kInMs; }

/** The opacity at linear progress `t` of a part moving from opacity `from` to `to`. */
inline float alphaAt(float from, float to, float t, bool reducedMotion) {
    const float k = (to < from && !reducedMotion) ? std::min(1.0f, t * (float)(kInMs / kOutMs)) : t;
    return from + (to - from) * k;
}

} // namespace synth::ui::markfade
