#pragma once

// The Settings choice "Track buttons with several tracks selected": its stored key and the words every surface shows.

#include <juce_data_structures/juce_data_structures.h>

namespace synth::ui {

// Off (the default): a press or a key changes all selected tracks to the same state. On: a press changes the clicked
// track only, and a key flips each selected track.
inline constexpr const char* kTrackButtonsClickedOnlyKey = "timelineTrackButtonsClickedOnly";

inline bool trackButtonsChangeClickedOnly(const juce::PropertiesFile* props) {
    return props != nullptr && props->getBoolValue(kTrackButtonsClickedOnlyKey, false);
}

struct TrackButtonsWords {
    static const char* label() { return "Track buttons with several tracks selected"; }
    static const char* allChoice() { return "Change all selected"; }
    static const char* clickedChoice() { return "Change only the clicked track"; }
    static const char* hint() {
        return "In the second mode, keys (R, I, M, S) still act on every selected track, each switching on its own.";
    }
    static const char* tooltip() {
        return "What a click on Record, Monitor, Mute or Solo does when several tracks are selected.";
    }
};

} // namespace synth::ui
