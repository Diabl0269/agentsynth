#pragma once

// PointCrowding.h -- how big a dot is drawn where dots crowd. No point editor hides a dot: it shrinks as its nearest
// neighbour comes closer on screen, and since the size is a continuous function of that distance, zooming changes it
// smoothly. Every function is pure.
#include <algorithm>
#include <cmath>
#include <juce_graphics/juce_graphics.h>
#include <limits>
#include <utility>
#include <vector>

namespace synth::ui::point_crowding {

/** From this distance to the nearest neighbour on, a dot has its full size. */
inline constexpr float kRoomyPx = 7.0f;
/** At this distance a dot is kSmallRadius; a run of dots closer still eases on toward the line's own width. */
inline constexpr float kTightPx = 3.0f;
inline constexpr float kSmallRadius = 2.5f;
/** The smallest dot: as wide as the line through it, so the densest run reads as the curve and nothing vanishes. */
inline constexpr float kLineRadius = 1.0f;

/** The distances, in pixels, from a dot to its nearest and second nearest neighbour (infinity without one). */
struct Spacing {
    float nearest = std::numeric_limits<float>::infinity();
    float second = std::numeric_limits<float>::infinity();

    void take(float distance) noexcept {
        if (distance < nearest)
            second = std::exchange(nearest, distance);
        else
            second = std::min(second, distance);
    }
    bool isCrowded() const noexcept { return nearest < kRoomyPx; }
};

/** The spacing of every dot of `places`, which run left to right. Each dot looks at a bounded number of neighbours, so
 *  the cost is linear in the dots; a distance of kRoomyPx or more is left at infinity. The distance is the real one,
 *  not along x: a square's two dots on one vertical edge are far apart, and a dense triangle's next-but-one dot can be
 *  nearer than its next. */
inline std::vector<Spacing> spacings(const std::vector<juce::Point<float>>& places) {
    constexpr size_t kMostNeighbours = 12;
    std::vector<Spacing> out(places.size());
    for (size_t i = 0; i < places.size(); ++i)
        for (size_t j = i + 1; j < places.size() && j <= i + kMostNeighbours; ++j) {
            if (std::abs(places[j].x - places[i].x) >= kRoomyPx)
                break;
            const float distance = places[i].getDistanceFrom(places[j]);
            if (distance >= kRoomyPx)
                continue;
            out[i].take(distance);
            out[j].take(distance);
        }
    return out;
}

inline float ease(float t) noexcept {
    t = juce::jlimit(0.0f, 1.0f, t);
    return t * t * (3.0f - 2.0f * t);
}

/** The radius to draw a dot of `fullRadius` at: full with room, easing to kSmallRadius as its nearest neighbour comes
 *  to kTightPx, and on to kLineRadius only when two neighbours are that near (a run, not one stacked pair). */
inline float radiusFor(Spacing spacing, float fullRadius) noexcept {
    if (!spacing.isCrowded())
        return fullRadius;
    if (spacing.nearest >= kTightPx || spacing.second >= kTightPx) {
        const float room = ease((spacing.nearest - kTightPx) / (kRoomyPx - kTightPx));
        return kSmallRadius + (fullRadius - kSmallRadius) * room;
    }
    return kLineRadius + (kSmallRadius - kLineRadius) * ease((spacing.second - 1.0f) / (kTightPx - 1.0f));
}

/** The radius of each picked dot of a group. One or two in a crowd stay at `fullRadius`; where the picked ones crowd
 *  each other on both sides (a stroke just drawn is selected whole) they shrink like any run, not into a thick band.
 *  `places` are the picked dots alone, left to right. */
inline std::vector<float> groupRadii(const std::vector<juce::Point<float>>& places, float fullRadius) {
    std::vector<float> radii;
    radii.reserve(places.size());
    for (const auto& spacing : spacings(places))
        radii.push_back(radiusFor({spacing.second, spacing.second}, fullRadius));
    return radii;
}

/** The disc of a dot of `fullRadius` a press must land in to take it ahead of a nearer one under it: the dot as drawn
 *  with `margin` to spare. Where dots crowd on both sides it is half the way to the nearest one, so there the nearest
 *  dot wins and every dot of a dense run can be picked. */
inline float pickDisc(Spacing spacing, float fullRadius, float margin) noexcept {
    const float drawn = radiusFor(spacing, fullRadius) + margin;
    return spacing.second < kRoomyPx ? std::min(drawn, spacing.nearest * 0.5f) : drawn;
}

/** An outline of `width` scaled with the dot it is drawn on. */
inline float outlineFor(float width, float radius, float fullRadius) noexcept {
    return width * juce::jlimit(0.0f, 1.0f, radius / fullRadius);
}

} // namespace synth::ui::point_crowding
