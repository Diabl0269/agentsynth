#pragma once

#include <juce_data_structures/juce_data_structures.h>

namespace synth {

// How many requests marked as the retry of an unusable answer this account sent today, so the price beside Recalculate
// is true before it is pressed. The service lets kFreeADay of them a UTC day through without counting a use and does
// not say how many are left, so the app keeps its own count, per account, in the user settings.
struct FreeRetryCount {
    static constexpr int kFreeADay = 5;
    static constexpr const char* kSettingPrefix = "aiFreeRetries.";

    /** `settings` null (no settings file yet) counts nothing. `account` is hashed, never stored. */
    static int usedToday(juce::PropertiesFile* settings, const juce::String& account, juce::int64 nowMs) {
        if (settings == nullptr)
            return 0;
        const auto stored = settings->getValue(keyFor(account));
        return stored.upToFirstOccurrenceOf(":", false, false).getLargeIntValue() == dayOf(nowMs)
                   ? juce::jmax(0, stored.fromFirstOccurrenceOf(":", false, false).getIntValue())
                   : 0;
    }
    static void add(juce::PropertiesFile* settings, const juce::String& account, juce::int64 nowMs) {
        if (settings == nullptr)
            return;
        settings->setValue(keyFor(account),
                           juce::String(dayOf(nowMs)) + ":" + juce::String(usedToday(settings, account, nowMs) + 1));
        settings->saveIfNeeded();
    }

private:
    static juce::int64 dayOf(juce::int64 ms) { return ms / (24LL * 60 * 60 * 1000); }
    static juce::String keyFor(const juce::String& account) {
        return kSettingPrefix + juce::String::toHexString(account.trim().toLowerCase().hashCode64());
    }
};

} // namespace synth
