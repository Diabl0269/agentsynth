#pragma once

// SectionDropHintLook.h: where the Sections strip's drop words sit and what they are painted in, free of any
// component, so the strip's paint and the guard test that enumerates every drag read the same rect, outline and
// colours.

#include "UI/Theme/ReadableText.h"
#include "UI/Theme/Theme.h"
#include <algorithm>
#include <juce_graphics/juce_graphics.h>

namespace synth::ui::sectionstrip {

constexpr float kHintPillH = 16.0f;
constexpr float kHintGap = 6.0f;    // between the strip's edge and the pill
constexpr float kHintNotchH = 5.0f; // how far the notch reaches into the gap; under kHintGap, so never onto the strip
constexpr float kHintNotchHalfW = 5.0f;

/** The pill's rect in strip coordinates: centred on the drop line at `lineX`, kept inside the strip's width, in the
 *  band just below the strip, or just above it when `roomBelow` is false. Never inside the strip's own row. */
inline juce::Rectangle<float> dropHintPillRect(float lineX, float pillWidth, float stripWidth, int stripHeight,
                                               bool roomBelow) noexcept {
    const float w = std::min(pillWidth, stripWidth);
    const float left = std::clamp(lineX - w * 0.5f, 0.0f, std::max(0.0f, stripWidth - w));
    const float y = roomBelow ? (float)stripHeight + kHintGap : -kHintGap - kHintPillH;
    return {left, y, w, kHintPillH};
}

struct DropHintShape {
    juce::Path outline;          // the pill and its notch as one closed path: filled and stroked as one piece
    juce::Point<float> notchTip; // where the notch points: the drop line's x, on the strip's side of the pill
};

/** The pill with a notch on the edge facing the strip (its top when `pill` is below it, its bottom when above), the
 *  tip exactly at `lineX` (held to the pill's width, which already covers every x on the strip). A rounded end has no
 *  flat edge to carry a notch, so near a strip end, where the pill stops and the line goes on, the corner beside the
 *  line squares off by as much as the notch needs and the notch's base is cut at the pill's side. Both change
 *  continuously with `lineX`, so nothing pops. */
inline DropHintShape dropHintShape(juce::Rectangle<float> pill, float lineX, bool roomBelow) {
    const float x0 = pill.getX(), x1 = pill.getRight(), y0 = pill.getY(), y1 = pill.getBottom();
    const float r = pill.getHeight() * 0.5f;
    const float tipX = std::clamp(lineX, x0, x1);
    const float baseL = std::max(x0, tipX - kHintNotchHalfW);
    const float baseR = std::min(x1, tipX + kHintNotchHalfW);
    const float nearL = std::min(r, baseL - x0); // the radii of the two corners on the notch's edge
    const float nearR = std::min(r, x1 - baseR);
    constexpr float quarter = juce::MathConstants<float>::halfPi;

    // Built with the notch on top, then mirrored when the pill sits above the strip.
    juce::Path path;
    const auto corner = [&path](float cx, float cy, float radius, float from) {
        if (radius > 0.0f)
            path.addCentredArc(cx, cy, radius, radius, 0.0f, from, from + quarter);
    };
    path.startNewSubPath(baseL, y0);
    path.lineTo(tipX, y0 - kHintNotchH);
    path.lineTo(baseR, y0);
    path.lineTo(x1 - nearR, y0);
    corner(x1 - nearR, y0 + nearR, nearR, 0.0f);
    path.lineTo(x1, y1 - r);
    corner(x1 - r, y1 - r, r, quarter);
    path.lineTo(x0 + r, y1);
    corner(x0 + r, y1 - r, r, 2.0f * quarter);
    path.lineTo(x0, y0 + nearL);
    corner(x0 + nearL, y0 + nearL, nearL, 3.0f * quarter);
    path.closeSubPath();

    juce::Point<float> tip{tipX, y0 - kHintNotchH};
    if (!roomBelow) {
        path.applyTransform(juce::AffineTransform::verticalFlip(y0 + y1));
        tip.y = y1 + kHintNotchH;
    }
    return {path, tip};
}

struct DropHintColours {
    juce::Colour fill; // the pill's body
    juce::Colour rim;  // its 1 px outline
    juce::Colour text; // the words
};

/** The pill in the theme's inverse: the primary text colour as its fill (light on a dark theme, dark on Daylight),
 *  the page background as its words and the accent as its rim, so it never reads as one more section block. */
inline DropHintColours dropHintColours(const synth::theme::Colors& colors) {
    const auto fill = colors.textPrimary;
    return {fill, colors.accent, synth::theme::readableTextOn(fill, colors.bg0)};
}

} // namespace synth::ui::sectionstrip
