#pragma once

#include <algorithm>
#include <juce_core/juce_core.h>

namespace synth {

// The one reading of how much AI a signed-in account has used this month. Every surface that shows the count (the
// pane's bottom badge, the Account tab, the plan card's Build tooltip) takes its numbers and words from here, so they
// cannot disagree: it is always how many are left of the monthly limit.
struct UsageSummary {
    bool known = false;
    int used = 0;
    int limit = 0;
    int left = 0;

    /** Known only for a signed-in account whose entitlement is known and whose limit is positive. */
    static UsageSummary of(bool signedInAndEntitled, int requestsUsed, int monthlyLimit) {
        UsageSummary summary;
        if (!signedInAndEntitled || monthlyLimit <= 0)
            return summary;
        summary.known = true;
        summary.used = requestsUsed;
        summary.limit = monthlyLimit;
        summary.left = std::max(0, monthlyLimit - requestsUsed);
        return summary;
    }

    /** "760 of 1000 left this month", empty until known. */
    juce::String sentence() const {
        return known ? juce::String(left) + " of " + juce::String(limit) + " left this month" : juce::String();
    }
    bool operator==(const UsageSummary& other) const {
        return known == other.known && used == other.used && limit == other.limit;
    }
};

} // namespace synth
