#pragma once

// PlaybackFlash.h (docs/modules/drum-kit.md#hit-light): whether playing a song may flash things (Preferences > "Flash
// drums and steps as they play"): the hit light on pads, drum row names and the hidden-pads line, the drum grid's
// hit flash and the step grid's page pulse. A click or a key on a pad lights it either way. Read live, message thread.
#include "UI/Layout/ReducedMotion.h"
#include <juce_data_structures/juce_data_structures.h>

namespace synth::ui {

inline constexpr const char* kPlaybackFlashKey = "playbackFlashes";
inline constexpr const char* kPlaybackFlashName = "Flash drums and steps as they play";

namespace detail {
inline bool& playbackFlashesFlag() {
    static bool on = true;
    return on;
}
} // namespace detail

inline bool playbackFlashes() { return detail::playbackFlashesFlag(); }
inline void setPlaybackFlashes(bool on) { detail::playbackFlashesFlag() = on; }

/** The saved Animations and flash choices, applied at launch so the first frame already follows them. */
inline void applySavedMotionSettings(juce::PropertiesFile& settings) {
    setAnimationMode(animationModeFromString(settings.getValue(kAnimationModeKey, "follow")));
    setPlaybackFlashes(settings.getBoolValue(kPlaybackFlashKey, true));
}

} // namespace synth::ui
