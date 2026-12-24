// ParkedDotMetrics.h -- where a parked cable's dot stands: the right edge of the tab or pad tile it waits on.
#pragma once

namespace synth::ui {

// How far the dot's near edge stands in from the right edge of its tab or pad tile; tab titles keep clear of it.
inline constexpr float kParkedEdgeMargin = 10.0f;
// The dot's diameter (ModuleComponent::kKnobLandingDotDiameter).
inline constexpr float kParkedDotDiameter = 7.0f;

} // namespace synth::ui
