#pragma once

// ToolHintDuration.h -- how long the status bar names a picked timeline tool: the setting's key, its three choices and
// their wording, shared by Settings, the command palette and the status-bar wiring so they cannot disagree. Read at
// use time (docs/timeline/edit-tools.md#the-tool-selected-hint).

#include <juce_data_structures/juce_data_structures.h>

namespace synth::ui {

inline constexpr const char* kToolHintDurationKey = "timelineToolHintDuration";
inline constexpr const char* kToolHintDurationName = "Timeline: tool hint duration";

struct ToolHintDurationChoice {
    const char* value; // what the settings file holds
    const char* label;
    int milliseconds;
};

inline constexpr ToolHintDurationChoice kToolHintDurations[] = {
    {"short", "Short (0.8 s)", 800}, {"normal", "Normal (1.2 s)", 1200}, {"long", "Long (2.5 s)", 2500}};
inline constexpr int kDefaultToolHintDuration = 1;

// The stored choice's index into kToolHintDurations; Normal when unset or unreadable.
inline int toolHintDurationIndex(const juce::PropertiesFile* settings) {
    if (settings != nullptr) {
        const auto stored = settings->getValue(kToolHintDurationKey);
        for (int i = 0; i < (int)std::size(kToolHintDurations); ++i)
            if (stored == kToolHintDurations[i].value)
                return i;
    }
    return kDefaultToolHintDuration;
}

inline int toolHintMilliseconds(const juce::PropertiesFile* settings) {
    return kToolHintDurations[toolHintDurationIndex(settings)].milliseconds;
}

} // namespace synth::ui
