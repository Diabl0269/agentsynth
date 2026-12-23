#pragma once

// Which details a loop's row, spoken description and footer list ("Sound list: show ..." in Preferences), stored as
// four bools in the user settings, all on when absent. The order of the fields is BPM, bars, length, key.

#include <juce_data_structures/juce_data_structures.h>

namespace synth::ui {

inline constexpr const char* kSoundRowShowBpmKey = "soundBrowserShowBpm";
inline constexpr const char* kSoundRowShowBarsKey = "soundBrowserShowBars";
inline constexpr const char* kSoundRowShowLengthKey = "soundBrowserShowLength";
inline constexpr const char* kSoundRowShowKeyKey = "soundBrowserShowKey";

struct SoundDetailFields {
    bool bpm = true;
    bool bars = true;
    bool length = true;
    bool key = true;

    bool operator==(const SoundDetailFields& other) const {
        return bpm == other.bpm && bars == other.bars && length == other.length && key == other.key;
    }
    bool operator!=(const SoundDetailFields& other) const { return !(*this == other); }

    /** `settings` may be null (a headless caller): then everything shows. */
    static SoundDetailFields from(const juce::PropertiesFile* settings) {
        if (settings == nullptr)
            return {};
        return {settings->getBoolValue(kSoundRowShowBpmKey, true), settings->getBoolValue(kSoundRowShowBarsKey, true),
                settings->getBoolValue(kSoundRowShowLengthKey, true),
                settings->getBoolValue(kSoundRowShowKeyKey, true)};
    }
};

} // namespace synth::ui
