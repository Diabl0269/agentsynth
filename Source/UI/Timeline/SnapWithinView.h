#pragma once

#include "UI/Timeline/TimelineViewState.h"

// SnapWithinView.h: the snap every beat-axis drag uses while its item must stay visible. Nearest-line rounding can
// land up to half a step past the edge of the view (a Bar snap with the pointer at the right edge puts a clip start on
// the next bar line, off screen); this keeps the item inside [low, high].
namespace synth::ui {

/** The snapped beat for `raw`, kept inside [low, high] (the visible span, in the caller's own beat coordinates).
 *  The nearest grid line when it lies inside; else the last line inside (at or below `high`, at or above `low`); when
 *  no line is inside (zoomed in past the grid) the edge itself, off the grid, so the item is still seen. Snap off only
 *  clamps. */
inline double snapBeatWithin(const TimelineViewState& view, double raw, double beatsPerBar, double low,
                             double high) noexcept {
    if (high < low)
        high = low;
    const double snapped = view.snapBeat(raw, beatsPerBar);
    if (snapped > high) {
        const double line = view.floorToGrid(high, beatsPerBar);
        return line >= low ? line : high;
    }
    if (snapped < low) {
        const double line = view.ceilToGrid(low, beatsPerBar);
        return line <= high ? line : low;
    }
    return snapped;
}

} // namespace synth::ui
