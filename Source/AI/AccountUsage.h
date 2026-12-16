#pragma once

#include "AI/AccountService.h"
#include "AI/UsageSummary.h"

namespace synth {

// The usage reading of an account snapshot (see UsageSummary). Kept apart from UsageSummary.h so the widely
// included UsageSummary need not pull in the account service.
inline UsageSummary usageSummaryOf(const AccountSnapshot& snapshot) {
    if (snapshot.state != AccountState::SignedIn) {
        auto out = UsageSummary::signedOutSummary();
        out.signingIn = snapshot.state == AccountState::SigningIn;
        return out;
    }
    auto summary = UsageSummary::of(snapshot.entitlementKnown, snapshot.requestsUsed, snapshot.monthlyRequestLimit);
    summary.pro = isProPlan(snapshot);
    summary.signedIn = true;
    summary.email = snapshot.email;
    summary.periodStartIso = snapshot.usagePeriodStartIso;
    return summary;
}

// "Pro · 8797 of 10000 left this month" for the Account tab: the plan and the same usage sentence the widget reads.
// Empty until the entitlement is known.
inline juce::String planUsageText(const AccountSnapshot& snapshot) {
    if (snapshot.state != AccountState::SignedIn || !snapshot.entitlementKnown)
        return {};
    const juce::String planLabel = isProPlan(snapshot) ? "Pro" : "Free";
    const auto usage = usageSummaryOf(snapshot);
    if (!usage.known)
        return planLabel;
    return planLabel + juce::String::fromUTF8(" \xc2\xb7 ") + usage.sentence();
}

// "Renews 18 Aug 2026" / "Ends 18 Aug 2026" for a Pro account with a known period end, else empty.
inline juce::String planPeriodLine(const AccountSnapshot& snapshot) {
    if (!isProPlan(snapshot) || snapshot.periodEndIso.isEmpty())
        return {};
    const auto end = juce::Time::fromISO8601(snapshot.periodEndIso);
    if (end == juce::Time())
        return {}; // unparseable: show nothing rather than a wrong date
    return juce::String(snapshot.cancelAtPeriodEnd ? "Ends " : "Renews ") + end.toString(true, false);
}

} // namespace synth
