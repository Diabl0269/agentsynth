// EQDotMetrics.h -- how big the Parametric EQ curve's dots and text are drawn. The card's curve draws at 1 (the canvas
// zoom scales it on screen); the EQ window's curve draws at eqWindowDotScale, never smaller than the card looks.
#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

class EQCurveComponent;

namespace synth::ui {

/** The size factor of a window curve of `curveSize`, for a card shown on screen at `cardScale` (the canvas zoom).
 *  At least max(1, cardScale), growing smoothly with the window up to kEqDotMaxGrowth above it. */
float eqWindowDotScale(juce::Rectangle<int> curveSize, float cardScale) noexcept;

/** The curve size eqWindowDotScale grows from (the window's curve at the smallest window), and its bounds. */
inline constexpr float kEqDotRefWidth = 460.0f;
inline constexpr float kEqDotRefHeight = 212.0f;
inline constexpr float kEqDotGrowthRate = 0.4f;
inline constexpr float kEqDotMaxGrowth = 0.75f;

/** Every live curve, so a window curve can ask how large the card's looks. Message thread only. */
void registerEqCurve(const EQCurveComponent& curve);
void unregisterEqCurve(const EQCurveComponent& curve);

} // namespace synth::ui
