#pragma once

// PointDotSizes.h -- the eased radii of a point editor's dots. Where a dot's size comes from is the editor's business
// (PointCrowding.h, and full size for a picked or pointed-at one); this only glides it when it jumps: an add, a delete,
// a stamp, an undo, a hover or a selection. A size that changes with the view or a drag is followed as it is.
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include <map>
#include <vector>

namespace synth::ui {

/** A dot at rest: `place` is where it is in the curve (not on screen), which finds it again when dots came or went
 *  and the keys are list positions. */
struct PointDot {
    KeyedPointTween::Key key = 0;
    juce::Point<double> place;
    float radius = 0.0f;
};

class PointDotSizes {
public:
    using Key = KeyedPointTween::Key;
    explicit PointDotSizes(juce::Component& owner)
        : tween_(owner) {}

    /** The dots as they rest from now on, left to right, with nothing new to glide (a paint, a zoom, a drag). */
    void follow(std::vector<PointDot> dots) { rested_ = std::move(dots); }
    /** The dots after a change that happened at once: each one that was there glides from the size it was drawn at.
     *  Dots pair in order when none came or went, else by place. */
    void changed(std::vector<PointDot> dots);
    void clear();

    /** The radius to draw dot `key` at now, resting at `radius`. */
    float drawn(Key key, float radius) const;
    /** The radius a dot that left in the last change was drawn at, or `fallback`. */
    float leaving(Key key, float fallback) const;

    KeyedPointTween& tweenForTest() noexcept { return tween_; }

private:
    void glide(const PointDot& from, const PointDot& to);

    std::vector<PointDot> rested_;
    std::map<Key, float> left_;
    KeyedPointTween tween_; // x: how far the drawn radius is from the resting one
};

} // namespace synth::ui
