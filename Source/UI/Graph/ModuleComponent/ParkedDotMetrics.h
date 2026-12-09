// ParkedDotMetrics.h -- where a parked cable's dot stands on the tab (left edge) or pad tile (right edge) it waits on.
#pragma once

namespace synth::ui {

// How far the dot's near edge stands in from the outer edge of its tab (left) or pad tile (right); tab titles keep
// clear of it.
inline constexpr float kParkedEdgeMargin = 10.0f;
// The dot's diameter (ModuleComponent::kKnobLandingDotDiameter).
inline constexpr float kParkedDotDiameter = 7.0f;

} // namespace synth::ui
