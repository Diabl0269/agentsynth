#pragma once

// SmoothCurve.h -- how a curve runs through a smooth point: one slope on both sides, never past the points it joins.
// A stretch between two points keeps their levels and follows a cubic from the slope at one end to the slope at the
// other. Slopes are given as a share of the stretch's own straight line, so 1 at both ends IS the straight line.
//
// The slope at a smooth point is the weighted harmonic mean of the two stretches' (Fritsch and Butland), and level at a
// peak, a valley or beside a jump or a flat stretch; that keeps every stretch between its two levels.

namespace synth {

struct StretchSlopes {
    double start = 1.0;
    double end = 1.0;
    /** The factors of along^3, along^2 and along in the rise from the first level to the second. */
    double cubed() const noexcept { return start + end - 2.0; }
    double squared() const noexcept { return 3.0 - 2.0 * start - end; }
    double plain() const noexcept { return start; }
    double riseAt(double along) const noexcept { return ((cubed() * along + squared()) * along + plain()) * along; }
};

/** The slope at a smooth point between two stretches, `widthA` wide rising `riseA` and `widthB` wide rising `riseB`. */
inline double smoothSlope(double widthA, double riseA, double widthB, double riseB) noexcept {
    if (widthA <= 0.0 || widthB <= 0.0 || riseA * riseB <= 0.0)
        return 0.0;
    const double a = 2.0 * widthB + widthA, b = widthB + 2.0 * widthA;
    return (a + b) / (a * widthA / riseA + b * widthB / riseB);
}

/** The slopes of the stretch from point `i` to `i + 1` of `count`. `point(k)` answers with x, y and smooth members; the
 *  curve's own two ends are never smooth. */
template <typename PointAt>
StretchSlopes stretchSlopes(int i, int count, PointAt&& point) noexcept {
    const auto &a = point(i), &b = point(i + 1);
    const double width = (double)b.x - (double)a.x, rise = (double)b.y - (double)a.y;
    StretchSlopes slopes;
    if (width <= 0.0 || rise == 0.0)
        return slopes;
    if (a.smooth && i > 0) {
        const auto& before = point(i - 1);
        slopes.start =
            smoothSlope((double)a.x - (double)before.x, (double)a.y - (double)before.y, width, rise) * width / rise;
    }
    if (b.smooth && i + 2 < count) {
        const auto& after = point(i + 2);
        slopes.end =
            smoothSlope(width, rise, (double)after.x - (double)b.x, (double)after.y - (double)b.y) * width / rise;
    }
    return slopes;
}

} // namespace synth
