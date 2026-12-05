// Concern: the placement rule of the chip beside the pointer (see PointerChipPlacement.h).
#include "PointerChipPlacement.h"

#include <algorithm>
#include <array>

namespace synth::ui {

namespace {
constexpr int kSideGap = 12; // from the pointer to the chip's near side edge
constexpr int kGap = 4;      // above or below the pointer's picture, and off the avoided rect

long long areaOf(juce::Rectangle<int> r) { return (long long)r.getWidth() * (long long)r.getHeight(); }
} // namespace

// The four corners round the pointer are tried in order of preference; when none is free (a pointer inside the avoided
// rect, as while Option turns up/down into the count, or a corner of the window) the free place beside the rect that is
// nearest the pointer is taken, so a wide box never sends the chip to its far end.
PointerChipPlacement placePointerChip(juce::Point<int> size, juce::Point<int> pointer, juce::Rectangle<int> cursor,
                                      juce::Rectangle<int> avoid, juce::Rectangle<int> area) {
    const int w = size.x, h = size.y;
    const int right = pointer.x + kSideGap;
    const int left = pointer.x - kSideGap - w;
    const int below = std::max(cursor.getBottom(), pointer.y) + kGap;
    const int above = std::min(cursor.getY(), pointer.y) - kGap - h;
    const int maxX = std::max(area.getX(), area.getRight() - w);
    const int maxY = std::max(area.getY(), area.getBottom() - h);
    const int insideX = juce::jlimit(area.getX(), maxX, right);
    const int insideY = juce::jlimit(area.getY(), maxY, below);

    const std::array<juce::Point<int>, 8> spots{{{right, below},
                                                 {right, above},
                                                 {left, below},
                                                 {left, above},
                                                 {avoid.getRight() + kGap, insideY},
                                                 {avoid.getX() - kGap - w, insideY},
                                                 {insideX, avoid.getBottom() + kGap},
                                                 {insideX, avoid.getY() - kGap - h}}};
    constexpr int kCorners = 4;
    PointerChipPlacement best, nearest;
    long long bestCovered = -1;
    int nearestDistance = -1;
    for (int i = 0; i < (int)spots.size(); ++i) {
        const juce::Rectangle<int> r(spots[(size_t)i].x, spots[(size_t)i].y, w, h);
        const juce::Rectangle<int> held(juce::jlimit(area.getX(), maxX, r.getX()),
                                        juce::jlimit(area.getY(), maxY, r.getY()), w, h);
        const long long covered = areaOf(held.getIntersection(avoid)) + areaOf(held.getIntersection(cursor));
        if (held == r && covered == 0) {
            if (i < kCorners)
                return {r, i};
            const int distance = held.getCentre().getDistanceFrom(pointer);
            if (nearestDistance < 0 || distance < nearestDistance) {
                nearest = {held, i};
                nearestDistance = distance;
            }
        }
        if (bestCovered < 0 || covered < bestCovered) {
            best = {held, i};
            bestCovered = covered;
        }
    }
    return nearestDistance >= 0 ? nearest : best;
}

} // namespace synth::ui
