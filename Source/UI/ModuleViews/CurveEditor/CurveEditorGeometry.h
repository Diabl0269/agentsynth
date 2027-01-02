#pragma once

#include "CurveModel.h"
#include "UI/Layout/PointEditing/PointViewZoom.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>
#include <vector>

namespace synth::ui {

/** Hit-test result kind for `CurveEditorGeometry::hitTest`. */
enum class CurveHitKind { None, Node, BendHandle };

struct CurveHitResult {
    CurveHitKind kind = CurveHitKind::None;
    int index = -1;
};

/** Default zero-duration-segment pixel width -- mirrors `CurveEditorGeometry::kZeroSegmentPx`
 *  (declared as a free constant so `CurveGeometryConfig`, below, can default against it without
 *  forward-declaring the class it configures). */
inline constexpr float kDefaultZeroSegmentPx = 12.0f;

/** Tunables for `CurveEditorGeometry`'s x mapping. */
struct CurveGeometryConfig {
    /** Floor under the visible time range (model units); the actual visible range is
     *  `max(totalDuration * 1.1, minVisibleRange)`, unless `explicitVisibleRange` is set. */
    double minVisibleRange = 0.0;
    /** Overrides the computed visible range entirely when set. */
    std::optional<double> explicitVisibleRange;
    /** Pixel width a zero-duration segment occupies on screen -- `kDefaultZeroSegmentPx` by
     *  default (the envelope card's plateau convention). The LFO card sets this to 0 so a step in
     *  a custom waveform draws as a true vertical line rather than a visible plateau. */
    float zeroSegmentPx = kDefaultZeroSegmentPx;
    /** The part of the visible range on screen: the mapping stretches so that this part fills the plot. */
    PointViewZoom view;
};

/** Pure pixel mapping for a `CurveModel` over a pixel rectangle — testable without a
 *  `juce::Component`. Constructed fresh whenever the model or bounds change (construction is
 *  O(numSegments), cheap enough to redo per paint/hit-test/drag).
 *
 *  x mapping is piecewise per segment: a zero-duration segment always occupies exactly
 *  `kZeroSegmentPx` on screen (the model value stays 0 — this is a display convention only);
 *  the remaining width (the bounds less `kNodeInsetPx` on each side) is shared among the real-duration
 *  segments in proportion to `duration / visibleRange`, where `visibleRange >= totalDuration` leaves headroom on the
 *  right of the last node to drag it further out. With a zoomed `view` every width is stretched alike, zero-duration
 *  ones included, so the whole picture scales round the pointer.
 */
class CurveEditorGeometry {
public:
    static constexpr float kZeroSegmentPx = kDefaultZeroSegmentPx;
    static constexpr float kHitRadiusPx = 10.0f;
    /** Vertical inset so a node at level 0 or 1 isn't clipped against the component edge. */
    static constexpr float kLevelInsetPx = 10.0f;
    /** A node dot's drawn radius, and the widest it grows (selected or hovered, plus its 2 px outline). */
    static constexpr float kNodeRadiusPx = 5.0f;
    static constexpr float kNodeMaxExtentPx = kNodeRadiusPx + 1.5f + 1.0f;
    /** Half the side of a corner, the radius of a smooth point, where corners are drawn as squares. */
    static constexpr float kCornerRadiusPx = 4.0f;
    /** Horizontal inset so the first and last node (at the component's left and right ends) draw whole. */
    static constexpr float kNodeInsetPx = 8.0f;
    static_assert(kNodeInsetPx >= kNodeMaxExtentPx, "the inset must hold a whole dot");

    CurveEditorGeometry(const CurveModel& model, juce::Rectangle<float> bounds, CurveGeometryConfig config = {});

    double getVisibleRange() const noexcept { return visibleRange_; }
    /** The x axis' pixels at fit: the plot less the room for a whole dot at each side. */
    juce::Rectangle<float> getAxisArea() const noexcept { return bounds_; }
    const PointViewZoom& getView() const noexcept { return config_.view; }
    /** Whether something at pixel `x` can show in the plot, `reach` px to each side of it included. At fit always. */
    bool isOnScreen(float x, float reach = 0.0f) const noexcept {
        return config_.view.isFit() ||
               (x >= bounds_.getX() - kNodeInsetPx - reach && x <= bounds_.getRight() + kNodeInsetPx + reach);
    }
    /** Where to sample a segment drawn from `x0` to `x1`, as progresses 0..1: `steps` even ones, and in a zoomed view,
     *  on the part that shows, as many more as keep a bend round. */
    std::vector<float> segmentSamples(float x0, float x1, int steps) const;

    // ---------- x <-> time (piecewise across segments) ----------
    float xForTime(double time) const;
    /** Inverse of `xForTime`. A point inside a zero-duration segment's plateau resolves to that
     *  segment's start time (there is no meaningful "progress" across a single time instant). */
    double timeForX(float x) const;

    // ---------- y <-> level ----------
    float yForLevel(float level) const;
    float levelForY(float y) const;

    juce::Point<float> nodePosition(int index) const;

    /** Bend-handle position for `segment`: the point ON THE CURVE at progress 0.5, so it tracks
     *  the curve as bend changes. `nullopt` (no handle drawn/hittable) for a zero-duration
     *  segment, a non-bendable segment, or one whose start/end levels are equal (flat — bend
     *  has no visible effect). */
    std::optional<juce::Point<float>> bendHandlePosition(int segment) const;

    juce::Point<float> playheadPosition(const CurvePlayhead& playhead) const;

    /** Nearest node within `kHitRadiusPx`, else nearest bend handle within radius, else None.
     *  Nodes take priority over handles. `order` is the nodes bottom to top (empty: index order): the topmost dot
     *  drawn over the point wins, and a distance tie goes to the higher one. A node
     *  with neither axis movable (fully pinned) is never hit. */
    CurveHitResult hitTest(juce::Point<float> point, std::vector<int> order = {}) const;

    /** A "nice" (1/2/5 x 10^n) time-axis tick step targeting ~60-100px spacing, as tick times
     *  from 0 to the visible range. */
    std::vector<double> computeGridTicks() const;

    /** Default tick-label formatter: "0", "250ms", "1s", "1.5s" style. Callers with different
     *  x units (e.g. an LFO's phase) supply their own formatter instead. */
    static juce::String defaultTimeLabel(double seconds);

private:
    void buildSegmentPixelSpans();
    int segmentForTime(double time) const;
    int segmentForX(float x) const;

    const CurveModel& model_;
    juce::Rectangle<float> bounds_; // the plot on screen
    // The whole axis, mostly beyond the plot when zoomed in; the same as bounds_ at fit.
    double axisLeft_ = 0.0;
    double axisWidth_ = 0.0;
    CurveGeometryConfig config_;

    double visibleRange_ = 1.0;
    // nodeXPx_[i] is node i's pixel x; size is numNodes. A trailing "tail" beyond the last node
    // (the drag headroom) is handled separately in xForTime/timeForX.
    std::vector<double> nodeXPx_;
};

} // namespace synth::ui
