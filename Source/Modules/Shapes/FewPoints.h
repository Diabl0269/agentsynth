#pragma once

// FewPoints.h -- a dense line (a pen's samples, a formula's curve) as the few points a person would draw it with:
// steps and corners stay sharp, everything else runs through smooth points.
#include "Modules/Lfo/LfoCustomWave.h"
#include <optional>
#include <vector>

namespace synth::shapes {

/** Points for `line` (ascending x; two points at one x are a step, bends and smooth flags are not read) that stay
 *  within `tolerance` of it, or nothing when that takes more than `maxPoints`. The ends are the line's own. */
std::optional<std::vector<LfoCustomWave::Point>> fewPoints(const std::vector<LfoCustomWave::Point>& line,
                                                           float tolerance, int maxPoints);

} // namespace synth::shapes
