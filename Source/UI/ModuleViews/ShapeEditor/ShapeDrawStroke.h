#pragma once

// ShapeDrawStroke.h -- what the pen drew on a shape curve and what that makes of the curve. No adapter and no UI, so
// the curve editor's draw gesture can use it. drawOnCurve is the drag's preview and commitOnCurve the release's
// write (CurveDrawGesture); they are the same for every pen except Free, whose release fits fewer points and bends.
#include "Modules/Lfo/LfoCustomWave.h"
#include "UI/Timeline/AutomationLanes/LaneShapes/DrawShape.h"
#include <juce_core/juce_core.h>
#include <vector>

namespace synth::ui {

/** What the pen drew: the shape, the stretch of the curve it covers and the numbers each shape needs. x is the
 *  curve's own axis (0..1), levels are curve y (0..1). */
struct ShapeDrawStroke {
    DrawShape shape = DrawShape::Sine;
    double x0 = 0.0;               ///< Line and periodic shapes: the stretch's start, x0 <= x1.
    double x1 = 1.0;               ///< ... and end.
    float y0 = 0.5f;               ///< Line: the level at x0.
    float y1 = 0.5f;               ///< Line: the level at x1.
    float lo = 0.5f;               ///< Periodic: the low points' level.
    float hi = 0.9f;               ///< Periodic: the high points' level.
    double cycleWidth = 1.0 / 3.0; ///< Periodic: the width of one cycle.
    /** Periodic, when not empty: one peak on each of these x (ascending) inside the stretch, in place of cycles of
     *  `cycleWidth` (a pitch grid's lines). */
    std::vector<double> peaks;
    /** Free and Steps: every mouse sample (x, y). Free's stretch is the samples' own extent, Steps' the cells of
     *  `cycleWidth` they touch. */
    std::vector<LfoCustomWave::Point> freehand;
    /** Free: the release writes corners and smooth points instead of bends. */
    bool roundsPoints = false;
};

/** The most cycles the count gesture asks for in one stretch (maxDrawableCycles lowers it to what fits). */
inline constexpr int kMaxDrawCycles = 256;

struct ShapeDrawResult {
    LfoCustomWave curve;  ///< The curve after the stroke (the input curve when nothing changes).
    bool changed = false; ///< False when the stroke draws nothing or was refused.
    juce::String refusal; ///< Why it was refused ("Too many points..."), else empty.
    double cycles = 0.0;  ///< Periodic: how many cycles it drew (fewer than asked when they did not fit).
    int peaks = 0;        ///< Periodic on a pitch grid: how many peaks it put on the lines (0 otherwise).
};

/** Replaces only the points inside the stroke's stretch with the stroke's points (the curve outside it is kept as
 *  it was). Periodic shapes shrink to the most whole cycles that fit under the curve's point cap; with `peaks` they
 *  put one peak on each line inside the stretch instead (a Sine thins its points to fit). One that cannot fit at all
 *  is refused with a sentence. The result is sanitised. */
ShapeDrawResult drawOnCurve(const LfoCustomWave& current, const ShapeDrawStroke& stroke);

/** What a release writes: drawOnCurve, except that a Free stroke becomes a few points with bent stretches that stay
 *  within 3% of the drawn height of what was drawn. Too slow to call per mouse move. */
ShapeDrawResult commitOnCurve(const LfoCustomWave& current, const ShapeDrawStroke& stroke);

} // namespace synth::ui
