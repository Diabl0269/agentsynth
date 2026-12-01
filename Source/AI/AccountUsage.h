#pragma once

#include "AI/AccountService.h"
#include "AI/UsageSummary.h"

namespace synth {

// The usage reading of an account snapshot (see UsageSummary). Kept apart from UsageSummary.h so the widely
// included song session need not pull in the account service.
inline UsageSummary usageSummaryOf(const AccountSnapshot& snapshot) {
    return UsageSummary::of(snapshot.state == AccountState::SignedIn && snapshot.entitlementKnown,
                            snapshot.requestsUsed, snapshot.monthlyRequestLimit);
}

} // namespace synth
