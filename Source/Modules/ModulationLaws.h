// ModulationLaws.h -- the modulation laws that are not ModuleBase::modulateNormalised, each beside its inverse: a
// module's render and its ModuleBase::cvForModulatedValue use the same constants and functions, so "what CV reaches
// this value" can never drift from what the CV does. docs/modules/modulation-cv-laws.md
#pragma once

#include <cmath>

namespace synth::modlaw {

// The oscillators' pitch and detune CVs: parameter units added per 1.0 of CV.
inline constexpr float kOctavesPerCv = 4.0f;
inline constexpr float kSemitonesPerCv = 12.0f;
inline constexpr float kCentsPerCv = 100.0f;

/** The inverse of `base + cv * unitsPerCv`, the law of a CV that adds a fixed number of parameter units. */
inline float offsetCv(float base, float value, float unitsPerCv) noexcept { return (value - base) / unitsPerCv; }

/** `base` swept by `cv` exponentially: +1 reaches `hi`, -1 reaches `lo`. All of `base`, `lo`, `hi` are positive. */
inline float exponentialSweep(float base, float cv, float lo, float hi) noexcept {
    if (cv > 0.0f)
        return base * std::pow(hi / base, cv);
    if (cv < 0.0f)
        return base * std::pow(lo / base, -cv);
    return base;
}

/** The inverse of exponentialSweep: the CV that takes `base` to `value`, 0 when `base` already sits on that end. */
inline float exponentialSweepCv(float base, float value, float lo, float hi) noexcept {
    const float end = value > base ? hi : lo;
    const float span = std::log(end / base);
    if (value == base || span == 0.0f)
        return 0.0f;
    const float amount = std::log(value / base) / span;
    return value > base ? amount : -amount;
}

/** The inverse of `base * 2^(cv * octavesPerCv)`. */
inline float octaveCv(float base, float value, float octavesPerCv) noexcept {
    return std::log2(value / base) / octavesPerCv;
}

} // namespace synth::modlaw
