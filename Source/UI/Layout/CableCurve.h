#pragma once

// CableCurve.h -- the one cubic bezier a cable is drawn and hit-tested along.
//
// p1 is ALWAYS the output (source) end and p2 ALWAYS the input (destination) end: the cable leaves
// p1 heading right and arrives at p2 heading right (entering from the left), the node-editor
// convention. Callers fix orientation at the call site; this function never inspects port types.

#include <algorithm>
#include <cmath>
#include <juce_graphics/juce_graphics.h>

namespace synth::ui {

// Shortest tangent handle, so a near-vertical cable still leaves and enters horizontally instead of
// collapsing onto a vertical line. Capped at half the vertical gap, so a short hop (a macro's interior jack
// to a member a few px away) keeps a gentle S instead of overshooting into a kink.
inline constexpr float kCableMinHandle = 50.0f;
// Longest handle for a backward cable. The handle is the full backward run up to this, which keeps the loop
// out of the output (and into the input) clearly visible; beyond it the loop stays bounded.
inline constexpr float kCableMaxBackHandle = 300.0f;

// The bezier's tangent handle length for a cable from p1 to p2.
inline float cableHandle(juce::Point<float> p1, juce::Point<float> p2) {
    const float dx = p2.x - p1.x;
    // Forward: half the run (the original curve, exact for dx >= 2 * kCableMinHandle).
    const float minHandle = std::min(kCableMinHandle, std::abs(p2.y - p1.y) * 0.5f);
    return dx >= 0.0f ? std::max(dx * 0.5f, minHandle) : juce::jlimit(kCableMinHandle, kCableMaxBackHandle, -dx);
}

// The canvas wall (x = 0) clips whatever is drawn left of it, so a wire stops this far short of it: room for its
// widest stroke.
inline constexpr float kCableWallInset = 6.0f;

// The handle at the input end, shortened just enough that the curve stays kCableWallInset right of the canvas wall.
// Only a backward cable near the wall is affected; the result changes continuously as a card moves, so nothing jumps.
// The output end needs none (its handle points right), nor does y (a cubic stays between its endpoints' heights).
inline float cableEndHandle(juce::Point<float> p1, juce::Point<float> p2) {
    float handle = cableHandle(p1, p2);
    if (p2.x - handle >= kCableWallInset)
        return handle;
    // x(t) falls linearly with the end handle, so each sample bounds it directly.
    constexpr int kSamples = 64;
    const float c1 = p1.x + handle;
    for (int i = 1; i < kSamples; ++i) {
        const float t = static_cast<float>(i) / static_cast<float>(kSamples);
        const float u = 1.0f - t;
        const float unhandled = u * u * u * p1.x + 3.0f * u * u * t * c1 + t * t * (3.0f * u + t) * p2.x;
        handle = std::min(handle, std::max(0.0f, (unhandled - kCableWallInset) / (3.0f * u * t * t)));
    }
    return handle;
}

inline juce::Path makeCablePath(juce::Point<float> p1, juce::Point<float> p2) {
    const float handle = cableHandle(p1, p2);
    const float endHandle = cableEndHandle(p1, p2);
    juce::Path wp;
    wp.startNewSubPath(p1);
    wp.cubicTo(p1.x + handle, p1.y, p2.x - endHandle, p2.y, p2.x, p2.y);
    return wp;
}

// Room around the curve for everything drawn along it: the casing, glow and hovered core strokes, the flow dots and
// the knob-landing dot.
inline constexpr float kCablePaintMargin = 12.0f;

// A box holding everything a cable paints, without building its path: a cubic never leaves the hull of its control
// points, and the midpoint carries the attenuverter knob (20 px) and the poly "xN" badge to its right. A paint whose
// clip misses this box can skip the cable, and a frame that moves the cable repaints this box before and after.
// The control points are spanned by min/max, not by unions of rectangles: a handle is a zero-height rectangle, and
// Rectangle::getUnion drops an empty one, which cut a backward cable's loops out of the box.
inline juce::Rectangle<float> cablePaintBounds(juce::Point<float> p1, juce::Point<float> p2) {
    const float handle = cableHandle(p1, p2);
    const float left = std::min({p1.x, p2.x, p2.x - cableEndHandle(p1, p2)});
    const float right = std::max({p1.x, p2.x, p1.x + handle});
    const auto curve =
        juce::Rectangle<float>::leftTopRightBottom(left, std::min(p1.y, p2.y), right, std::max(p1.y, p2.y))
            .expanded(kCablePaintMargin);
    const auto mid = (p1 + p2) * 0.5f;
    return curve.getUnion({mid.x - 12.0f, mid.y - 12.0f, 72.0f, 24.0f});
}

} // namespace synth::ui
