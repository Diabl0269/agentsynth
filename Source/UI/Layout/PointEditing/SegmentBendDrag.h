// SegmentBendDrag.h -- dragging the segment between two dots so the curve follows the pointer. Pure math shared by the
// curve editor (the half-way helpers) and the automation lanes (a press on the line);
// docs/timeline/automation-points.md.
//
// The lane drag is ABSOLUTE: the curve passes under the pointer. A lane segment is value = s + (e - s) * x^g with
// g = 2^(2t); pressing at fraction xp along the segment and dragging to a row `along` pixels from the start row toward
// the end row (S pixels away) wants x^g == p at xp, with p = along / S, so g = ln p / ln xp and t = log2(g) / 2: one
// closed form, so away from the ends the curve is where the pointer is and retracing the path retraces the curve;
// travel past an end row counts for kHoldExitPx at most (the drag rebases there), so turning back moves the line at
// once. (The old relative drag moved the half-way point and eased its travel; it bent against a wall at tension +1 and
// could not reach the end row.) The press itself never jumps the curve: `offset_` is the gap between the pointer and
// the curve at the press, kept for the whole drag.
//
// The two ends: at or past the start row the segment is a Hold (a step at the right point), at or past the end row a
// Jump (a step at the left point). What is drawn is a function of the pointer's row alone, so a still pointer draws a
// still line. Every shape is placed on one scale in drawn pixels (how far the line moves, SegmentBendDrag.cpp); beside
// each end an ease, reaching at least kStepZonePx from the row, takes the curve along that scale onto the step itself
// kEndRowSlackPx before the row, the same pixel the drag becomes the Hold or the Jump, each pixel moving the line
// within a few times its even share (less on a short segment), so every pixel up to the step moves the line. A pointer
// within kEndRowSlackPx of a row, moving toward it, is on it; once a step, the pointer must come kHoldExitPx back past
// that slack to leave it, so a jitter on the end row keeps one shape and one bubble.
#pragma once

#include <vector>

namespace synth::ui {

/** The sign that turns a pixel delta (y down) into a bend delta whose positive direction bulges toward the END value,
 *  so that dragging up makes the curve bulge up: -1 for a rising segment, +1 for a falling one. */
float upwardBendSign(double startValue, double endValue);

/** Fraction of the way from the start value to the end value the lane's curve has reached at the segment's half-way
 *  beat for `tension` (clamped to +-kMaxLaneTension); 0.5 for a straight line. */
double midFractionForTension(float tension);
/** The tension whose half-way fraction is `fraction`, clamped to the range lanes allow. */
float tensionForMidFraction(double fraction);

/** The least and greatest half-way fraction a lane tension reaches (tension +kMaxLaneTension and -kMaxLaneTension). */
double minMidFraction();
double maxMidFraction();

/** The pointer must come this far back past an end row's slack (kEndRowSlackPx) to leave its step (Hold or Jump). */
constexpr double kHoldExitPx = 2.0;
/** A pointer this close to an end row is on it: the end row and the press offset are fractional (up to half a pixel
 *  each) while pointer rows are whole pixels, so the pixel a user sees the dot on may sit just under 1 px short. */
constexpr double kEndRowSlackPx = 1.0;
/** The shortest stretch before either end row where the curve eases onto the step. */
constexpr double kStepZonePx = 6.0;
/** The press fraction along a segment is kept inside this, so a press at an end never divides by a log of 0 or 1. */
constexpr double kMinPressFraction = 0.02;
constexpr double kMaxPressFraction = 0.98;
/** Shift held: the pointer's travel counts for this much. */
constexpr double kFineBendScale = 0.1;

/** What a bend drag draws and a release commits: the curve, the Hold at the start value or the Jump to the end value.
 */
enum class LaneBendKind { Curve, Hold, Jump };

struct LaneBend {
    float tension = 0.0f;
    bool hold = false;
    bool jump = false;
};

/** One lane bend drag: feed it the pointer's y per event; Shift scales each step by kFineBendScale. The segment runs
 *  from `startY` to `endY` pixels and is `widthPx` wide as drawn, pressed at beat fraction `xp` and row `pressY`. What
 *  it returns is what a release commits: the curve, the hold or the jump. A flat segment keeps `tension` and `was`. */
class LaneBendDrag {
public:
    LaneBendDrag() = default;
    LaneBendDrag(double startY, double endY, float tension, LaneBendKind was, double xp, double pressY, double widthPx);

    /** The state after the pointer moved to `y`. */
    LaneBend moveTo(double y, bool fine);

private:
    double startY_ = 0.0;
    double endY_ = 0.0;
    double xp_ = 0.5;
    float tension_ = 0.0f;
    LaneBendKind was_ = LaneBendKind::Curve;
    LaneBendKind kind_ = LaneBendKind::Curve;
    double offset_ = 0.0;
    double pressY_ = 0.0;
    double lastY_ = 0.0;
    double travel_ = 0.0;

    struct Ease {
        double length = 0.0;
        double a = 0.0;
        double b = 0.0;
    };
    double span_ = 0.0;
    double width_ = 0.0;
    std::vector<double> scaleT_;
    std::vector<double> scaleV_;
    double holdV_ = 0.0;
    double jumpV_ = 1.0;
    double pressAlong_ = 0.0;
    double pressScale_ = 0.5;
    double startEdge_ = 0.0;
    double endEdge_ = 0.0;
    double holdFrom_ = 0.0;
    double jumpFrom_ = 0.0;
    double exitDebt_ = 0.0;
    double repayFrom_ = 0.0;
    double startAnchor_ = 0.0;
    double endAnchor_ = 1.0;
    Ease startEase_;
    Ease endEase_;
    double startBlend_ = 0.0;
    double endBlend_ = 0.0;

    void buildScale();
    double scaleOf(double tension) const;
    double tensionAt(double scale) const;
    double followScale(double along) const;
    double followSlope(double along) const;
    void planShape();
    double easedScale(double along) const;
    double correctedScale(double along) const;
    double lineScale(double along) const;
    double drawnScale(double along) const;
    double repayExit(double along, double toward);
};

} // namespace synth::ui
