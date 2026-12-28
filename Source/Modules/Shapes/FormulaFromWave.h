#pragma once

// FormulaFromWave.h -- the way back from a drawn curve to a line of maths: the ShapeFormula text that draws it. There
// is an answer for every curve, whatever it is made of. Message thread; under a millisecond or two.
#include <juce_core/juce_core.h>

namespace synth {
struct LfoCustomWave;
}

namespace synth::shapes {

struct FittedFormula {
    juce::String text; ///< always reads as a ShapeFormula of x
    float miss = 0.0f; ///< the farthest it is from the curve anywhere, as a share of the full height (0 to 1)
};

/** `wave` must be sanitised. The shortest of: corners and jumps written out, a few waves added up, every stretch
 *  written out. The first two are taken only when they stay within kMostMiss of the curve; the last always does. */
FittedFormula formulaFromWave(const LfoCustomWave& wave);

inline constexpr float kMostMiss = 0.02f;

} // namespace synth::shapes
