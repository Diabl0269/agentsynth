// EQCurveKeyStep.h -- how far one Alt+arrow tap moves a band on the Parametric EQ curve, and how slowly a held arrow
// starts. One set of numbers for the plain press (EQCurveKeyboard.cpp) and the press that begins a hold
// (EQCurveKeyGlide.cpp), so the two never disagree about the first step.
#pragma once

namespace eq_key_step {

// A tap is a tenth of a semitone and a tenth of a dB: at 1 kHz about 5.8 Hz, fine enough to tune by ear. Ctrl+Shift
// (the shared fine move) is a quarter of it.
inline constexpr float kTapOctaves = 1.0f / 120.0f;
inline constexpr float kTapGainDb = 0.1f;
inline constexpr float kFineFactor = 0.25f;

// A held arrow starts at this fraction of the axis range per second (the other point editors start at 0.15 and are
// moved by a coarse tap; here the tap is tiny, so a quick start would hop past it) and ramps to the shared cap.
inline constexpr double kHoldStartRangePerSecond = 0.02;

} // namespace eq_key_step
