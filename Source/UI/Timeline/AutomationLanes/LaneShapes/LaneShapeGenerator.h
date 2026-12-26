#pragma once

#include "Modules/Lfo/LfoCustomWave.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include <cstdint>
#include <vector>

namespace synth::ui {

// Pure breakpoint generation for the periodic Draw shapes. No doc, no UI: the gesture and the lane-range
// stamp both call these and commit the result through TimelineDoc::editBreakpoints themselves.

/** Points per cycle of a stamped sine (Linear segments). */
inline constexpr int kSinePointsPerCycle = 16;

/** The ramp points a smoothed Noise step eases over (with its start point, kNoiseRampPoints + 1 per step). */
inline constexpr int kNoiseRampPoints = 6;

/** What makes one Noise stroke: its random values (the same seed draws the same ones) and how far each step eases
 *  from the value before it, 0 (hard steps) to 1 (eases over the whole step). */
struct NoiseStroke {
    std::uint64_t seed = 0;
    double smooth = 0.0;
};

/** The value, 0 to 1, of step `step` of the stroke seeded `seed`. */
double noiseStepValue(std::uint64_t seed, long long step) noexcept;

/**
 * The breakpoints of `shape` repeated every `cycleBeats` over [startBeat, endBeat], swinging between
 * `lo` and `hi`. Sorted by beat, beats unique, the last point exactly at `endBeat` (Linear) so the
 * segment into any point after the span keeps its meaning. Empty for a non-periodic shape, an empty
 * span or a non-positive cycle. Callers check estimateShapePointCount() first: the count is unbounded.
 * `sinePointsPerCycle` thins a Sine's cycles (16 by default; 8 or 4 for a denser stretch under a point cap); the
 * other shapes ignore it. Noise reads `noise`, and its `cycleBeats` is one step. Formula reads `formula`, one cycle
 * drawn with straight segments (empty without one).
 */
std::vector<synth::AutomationLane::Breakpoint> generateShapePoints(DrawShape shape, double startBeat, double endBeat,
                                                                   double cycleBeats, double lo, double hi,
                                                                   int sinePointsPerCycle = kSinePointsPerCycle,
                                                                   NoiseStroke noise = {},
                                                                   const synth::LfoCustomWave& formula = {});

/** An upper bound on generateShapePoints()'s size, computed without generating; 0 when it would be empty. */
long long estimateShapePointCount(DrawShape shape, double startBeat, double endBeat, double cycleBeats,
                                  int sinePointsPerCycle = kSinePointsPerCycle, double noiseSmooth = 0.0,
                                  const synth::LfoCustomWave& formula = {});

/** How far before its cycle's end a saw's top (Hold) point sits, so the drop lands on the next cycle's start. */
double sawDropBeats(double cycleBeats) noexcept;

} // namespace synth::ui
