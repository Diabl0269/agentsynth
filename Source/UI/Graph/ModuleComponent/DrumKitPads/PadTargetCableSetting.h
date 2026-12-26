#pragma once

// The user setting behind the Drum Kit's pad-to-instrument cable (docs/modules/drum-kit.md#instrument-pads), and the
// name Preferences and Cmd+K both give it. Off by default.
namespace synth::ui {

inline constexpr const char* kPadTargetCableKey = "drumPadTargetCable";
inline constexpr const char* kPadTargetCableName = "Drum Kit: draw a cable from a pad to its instrument";

} // namespace synth::ui
