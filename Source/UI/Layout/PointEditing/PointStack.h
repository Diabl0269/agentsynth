#pragma once

// PointStack.h -- the stacking of overlapping dots in a point editor: one bottom-to-top order for painting and for the
// press, so the dot seen on top is the dot grabbed.
#include <algorithm>
#include <juce_graphics/juce_graphics.h>
#include <numeric>
#include <vector>

namespace synth::ui {

/** Indices 0..count-1 bottom to top: by `rankOf(index)`, equal ranks in index order. */
template <typename RankOf>
std::vector<int> pointStackOrder(int count, RankOf rankOf) {
    std::vector<int> order((size_t)juce::jmax(0, count));
    std::iota(order.begin(), order.end(), 0);
    std::stable_sort(order.begin(), order.end(), [&](int a, int b) { return rankOf(a) < rankOf(b); });
    return order;
}

/** The dot a press at `point` takes, or -1: the topmost one drawn over it (within `discOf(index)` of
 *  `centreOf(index)`), else the nearest that `reaches(centre)`, a tie going to the one higher in `order`. */
template <typename CentreOf, typename DiscOf, typename Reaches>
int pickStacked(const std::vector<int>& order, juce::Point<float> point, CentreOf centreOf, DiscOf discOf,
                Reaches reaches) {
    int nearest = -1;
    float nearestDistance = 0.0f;
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const juce::Point<float> centre = centreOf(*it);
        const float distance = centre.getDistanceFrom(point);
        if (distance <= discOf(*it))
            return *it;
        if (reaches(*it, centre) && (nearest < 0 || distance < nearestDistance)) {
            nearest = *it;
            nearestDistance = distance;
        }
    }
    return nearest;
}

} // namespace synth::ui
