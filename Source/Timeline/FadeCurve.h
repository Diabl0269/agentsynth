// FadeCurve.h
//
// The ONE shape of an audio clip's fade, shared by what plays (TimelineAudioSourceModule::fadeGainAt, the crossfade
// in TimelineSnapshot::buildFrom) and what is drawn (the clip lane's and the audio clip editor's fade ramp), so the
// picture and the sound are the same curve. Pure and header-only; safe on the audio thread (no allocation, no locks).
//
// A fade's curve runs -1..1 and 0 is the straight (linear) ramp. The shape is the power curve g(t) = t^k with
// k = 4^(-curve), t running 0 at the silent end to 1 at full level: the same power family the automation lanes bend
// with (AutomationKernel.h). A curve above 0 bows the ramp up (k < 1: it rises fast out of silence and eases into
// full level, the "fast" or logarithmic-sounding fade), below 0 it sags (k > 1: it stays quiet longer, the slow or
// exponential fade). A fade out measures t from the clip's end, so the same curve value bows the same way on both
// sides: up means louder for longer through the fade.
#pragma once

#include <algorithm>
#include <cmath>

namespace synth {

inline constexpr double kMinFadeCurve = -1.0;
inline constexpr double kMaxFadeCurve = 1.0;

inline constexpr bool isValidFadeCurve(double curve) noexcept {
    return curve >= kMinFadeCurve && curve <= kMaxFadeCurve; // false for NaN
}

inline double clampFadeCurve(double curve) noexcept {
    return std::isfinite(curve) ? std::clamp(curve, kMinFadeCurve, kMaxFadeCurve) : 0.0;
}

// The exponent k of the power curve; 1 for a straight fade.
inline double fadeCurveExponent(double curve) noexcept { return std::pow(4.0, -clampFadeCurve(curve)); }

// The fade's gain at `t` (clamped to 0..1) with exponent `exponent` (fadeCurveExponent). Exactly `t` for k == 1, so a
// straight fade plays bit for bit what the linear fade always did.
inline double fadeCurveGainWithExponent(double t, double exponent) noexcept {
    const double x = std::clamp(t, 0.0, 1.0);
    return exponent == 1.0 ? x : std::pow(x, exponent);
}

// The fade's gain at `t` (0 silent end .. 1 full level) for `curve` (-1..1, 0 straight).
inline double fadeCurveGain(double t, double curve) noexcept {
    return curve == 0.0 ? std::clamp(t, 0.0, 1.0) : fadeCurveGainWithExponent(t, fadeCurveExponent(curve));
}

} // namespace synth
