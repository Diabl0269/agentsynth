#pragma once

#include "AI/AccountService.h"
#include <algorithm>

namespace synth {

// The one reading of how much AI a signed-in account has used this month. Every surface that shows the count (the
// pane's bottom badge, the Account tab, the plan card's Build tooltip) takes its numbers and words from here, so they
// cannot disagree: it is always how many are left of the monthly limit.
struct UsageSummary {
    bool known = false;
    int used = 0;
    int limit = 0;
    int left = 0;

    static UsageSummary of(const AccountSnapshot& snapshot) {
        UsageSummary summary;
        if (snapshot.state != AccountState::SignedIn || !snapshot.entitlementKnown || snapshot.monthlyRequestLimit <= 0)
            return summary;
        summary.known = true;
        summary.used = snapshot.requestsUsed;
        summary.limit = snapshot.monthlyRequestLimit;
        summary.left = std::max(0, snapshot.monthlyRequestLimit - snapshot.requestsUsed);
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
