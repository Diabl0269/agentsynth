#pragma once

// ShapeDrawing.h -- the automation lane's draw shapes applied to a shape curve. The periodic shapes come from the
// lane's own generator (LaneShapeGenerator), so a sine here and a sine drawn on a lane are the same points. The
// freehand pen previews its stroke thinned with the lane Pencil's rule (AutomationRecorder::thinPoints) and writes it
// on release fitted to a few points and bends (fitWavePoints, as "Create custom LFO" does).
//
// drawOnCurve computes the drag's preview and commitOnCurve the release's write (CurveDrawGesture). They give the
// same curve for every pen except Free.
#include "ShapeDrawStroke.h"
#include "ShapeListAdapter.h"

namespace synth::ui {

/** The most whole cycles `stroke` (its shape, stretch, levels, no peaks, not freehand) can draw over `current`: the
 *  largest n in 1..kMaxDrawCycles for which drawOnCurve at a cycle width of span/n draws exactly n cycles (the point
 *  cap and a Sine's thinning decide it). The count gesture clamps to this, so the count asked is the count drawn. */
int maxDrawableCycles(const LfoCustomWave& current, const ShapeDrawStroke& stroke);

/** The stroke a whole-curve draw makes: the full width, `range.cycles` cycles between `range.lo` and `range.hi`, and
 *  for Line the curve's own end levels. Free has no stroke (a default one that draws nothing). */
ShapeDrawStroke wholeCurveStroke(DrawShape shape, const LfoCustomWave& current, const ShapeDrawRange& range);

/** The same stroke over x0..x1 only (the keyboard route's selected stretch): Line joins the levels the curve has at
 *  the two ends. */
ShapeDrawStroke spanStroke(DrawShape shape, const LfoCustomWave& current, const ShapeDrawRange& range, double x0,
                           double x1);

/** The curve `shape` makes of `current` over the full width (Free changes nothing). */
LfoCustomWave curveForDrawShape(DrawShape shape, const LfoCustomWave& current, const ShapeDrawRange& range);

} // namespace synth::ui
