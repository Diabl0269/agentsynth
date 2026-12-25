#pragma once

#include <array>
#include <cstddef>
#include <memory>

namespace synth {
struct LfoCustomWave; // Source/Modules/Lfo/LfoCustomWave.h
}

namespace synth::ui {

// What the Draw tool puts on an automation lane. Free is the freehand pen (Shift+drag still draws a
// straight line), Line is a straight line, and the periodic shapes are stamped into a dragged box or
// over a lane range (Noise is stamped the same way, one random value per "cycle", which it calls a step). The
// enumerator order is the flyout's top-to-bottom order and the Shift+digit default of each shape's shortcut (Free =
// Shift+1). Formula is the curve typed into the formula box; it is the list's last row, has no shortcut and is stamped
// like the periodic shapes. Append new shapes before it.
enum class DrawShape {
    Free,
    Line,
    Sine,
    Triangle,
    Saw,
    Square,
    Noise,
    Formula,
};

/** How many enumerators there are, for a table indexed by shape. */
inline constexpr std::size_t kDrawShapeCount = static_cast<std::size_t>(DrawShape::Formula) + 1;

// The ready-made shapes, each with its Shift+digit default. Formula is left out: it needs its box first.
inline constexpr std::array<DrawShape, 7> kAllDrawShapes{
    DrawShape::Free, DrawShape::Line,   DrawShape::Sine,  DrawShape::Triangle,
    DrawShape::Saw,  DrawShape::Square, DrawShape::Noise,
};

// The shapes the module shape windows draw with: Noise is a lane shape only (an LFO has its own Sample & Hold).
inline constexpr std::array<DrawShape, 6> kWindowDrawShapes{
    DrawShape::Free, DrawShape::Line, DrawShape::Sine, DrawShape::Triangle, DrawShape::Saw, DrawShape::Square,
};

/** True for the shapes that repeat once per cycle (stamped into a box), false for Free and Line. */
constexpr bool isPeriodicShape(DrawShape shape) noexcept {
    return shape == DrawShape::Sine || shape == DrawShape::Triangle || shape == DrawShape::Saw ||
           shape == DrawShape::Square || shape == DrawShape::Noise || shape == DrawShape::Formula;
}

/** The shape's one-word name: "Sine". The row and button title is this plus " shape". */
constexpr const char* drawShapeName(DrawShape shape) noexcept {
    switch (shape) {
    case DrawShape::Free:
        return "Free";
    case DrawShape::Line:
        return "Line";
    case DrawShape::Sine:
        return "Sine";
    case DrawShape::Triangle:
        return "Triangle";
    case DrawShape::Saw:
        return "Saw";
    case DrawShape::Square:
        return "Square";
    case DrawShape::Noise:
        return "Noise";
    case DrawShape::Formula:
        return "Formula";
    }
    return "Free";
}

/** The digit of a ready-made shape's default Shift+digit shortcut (1..7). */
constexpr int drawShapeKeyDigit(DrawShape shape) noexcept { return static_cast<int>(shape) + 1; }

/** One cycle of what the Formula shape stamps; null until a formula was used. */
using FormulaWave = std::shared_ptr<const synth::LfoCustomWave>;

/** The next ready-made shape in flyout order, wrapping from the last (and from Formula) back to Free. */
constexpr DrawShape nextDrawShape(DrawShape shape) noexcept {
    const auto next = static_cast<std::size_t>(shape) + 1;
    return next < kAllDrawShapes.size() ? kAllDrawShapes[next] : kAllDrawShapes[0];
}

} // namespace synth::ui
