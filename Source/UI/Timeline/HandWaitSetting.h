#pragma once

// HandWaitSetting.h -- how long a Read lane waits after your hand leaves its knob before it glides back: the setting's
// key, name, range and wording, shared by Settings, the command palette and MainComponent, which hands the value to the
// recorder on every change (docs/timeline/hand-on-a-lane.md#the-wait).

#include "Timeline/AutomationRecorder.h"
#include <juce_data_structures/juce_data_structures.h>

namespace synth::ui {

inline constexpr const char* kHandWaitKey = "automationHandWaitSeconds";
inline constexpr const char* kHandWaitName = "Automation: take the knob back after";
inline constexpr const char* kHandWaitTip =
    "Turn a knob while its automation plays and your hand wins. This is how long the automation waits after you let go "
    "before it glides back. 0 to 2 seconds; applies at once.";
inline constexpr double kMaxHandWaitSeconds = 2.0;
inline constexpr double kDefaultHandWaitSeconds = AutomationRecorder::kHandLingerMs / 1000.0;

// What the field can show: hundredths of a second, 0 to 2.
inline double clampHandWaitSeconds(double seconds) noexcept {
    return std::round(juce::jlimit(0.0, kMaxHandWaitSeconds, seconds) * 100.0) / 100.0;
}

inline double handWaitSeconds(const juce::PropertiesFile* settings) {
    return clampHandWaitSeconds(settings == nullptr ? kDefaultHandWaitSeconds
                                                    : settings->getDoubleValue(kHandWaitKey, kDefaultHandWaitSeconds));
}

// "0.25", "1", "0": no trailing zeros.
inline juce::String handWaitText(double seconds) { return juce::String(clampHandWaitSeconds(seconds)); }

} // namespace synth::ui
