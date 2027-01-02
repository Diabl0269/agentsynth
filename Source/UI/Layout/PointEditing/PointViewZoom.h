#pragma once

// PointViewZoom.h -- the part of a point editor's x axis that is on screen. The whole axis is 0..1; the view shows
// `span` of it from `start`. Pure: what moves it is PointZoomView.h. View state only, never saved and never an edit.
#include <algorithm>
#include <cmath>
#include <juce_core/juce_core.h>

namespace synth::ui {

struct PointViewZoom {
    static constexpr double kMaxZoom = 64.0;

    double start = 0.0;
    double span = 1.0;

    bool operator==(const PointViewZoom& o) const noexcept { return start == o.start && span == o.span; }
    double zoom() const noexcept { return 1.0 / span; }
    /** The whole axis is on screen. */
    bool isFit() const noexcept { return span >= 1.0; }
    double end() const noexcept { return start + span; }

    PointViewZoom clamped() const noexcept {
        const double s = juce::jlimit(1.0 / kMaxZoom, 1.0, span);
        // A whisker from fit is fit, so zooming out always lands on the plain view.
        const double whole = s > 1.0 - 1.0e-6 ? 1.0 : s;
        return {juce::jlimit(0.0, 1.0 - whole, start), whole};
    }
    /** `factor` above 1 zooms in. What is at `anchor` (a place on the axis) stays where it is on screen, unless the
     *  end of the axis is in the way. */
    PointViewZoom zoomedAround(double anchor, double factor) const noexcept {
        if (!std::isfinite(factor) || factor <= 0.0)
            return *this;
        const double s = juce::jlimit(1.0 / kMaxZoom, 1.0, span / factor);
        return PointViewZoom{anchor - (anchor - start) * (s / span), s}.clamped();
    }
    PointViewZoom pannedBy(double distance) const noexcept { return PointViewZoom{start + distance, span}.clamped(); }
    /** The nearest view of this size that shows `place` at least `margin` (a share of the span) inside its edges; this
     *  view when it already does. */
    PointViewZoom showing(double place, double margin) const noexcept {
        const double inset = span * margin;
        if (place < start + inset)
            return PointViewZoom{place - inset, span}.clamped();
        if (place > end() - inset)
            return PointViewZoom{place + inset - span, span}.clamped();
        return *this;
    }
    /** Part of the way to `to`, 0..1. The start follows the span, so whatever both views show at one pixel stays at it
     *  the whole way. */
    PointViewZoom towards(const PointViewZoom& to, double t) const noexcept {
        if (t >= 1.0)
            return to;
        if (std::abs(to.span - span) < 1.0e-9)
            return PointViewZoom{start + (to.start - start) * t, to.span}.clamped();
        const double s = span * std::pow(to.span / span, t);
        return PointViewZoom{start + (to.start - start) * (s - span) / (to.span - span), s}.clamped();
    }

    // ---- Pixels: the axis drawn over `left`..`left + width` at fit ----
    double pixelFor(double place, double left, double width) const noexcept {
        return left + (place - start) / span * width;
    }
    double placeFor(double pixel, double left, double width) const noexcept {
        return width > 0.0 ? start + (pixel - left) / width * span : start;
    }
    /** Where something drawn at `pixel` in this view is drawn in `now`. */
    double rebased(double pixel, const PointViewZoom& now, double left, double width) const noexcept {
        return now.pixelFor(placeFor(pixel, left, width), left, width);
    }
};

} // namespace synth::ui
