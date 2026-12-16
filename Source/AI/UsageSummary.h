#pragma once

#include <algorithm>
#include <juce_core/juce_core.h>

namespace synth {

// The one reading of how much AI an account has used this month. Every surface that shows the count (the title bar's
// usage widget and its card, the Account tab) takes its numbers and words from here, so they cannot disagree. Cards
// in the chat never show it: they say only what an action costs. Built from an account snapshot by usageSummaryOf
// (AI/AccountUsage.h).
struct UsageSummary {
    /** The monthly allowances the app names in its words; the server's own limit is what the numbers use. */
    static constexpr int kFreeMonthlyUses = 30;
    static constexpr int kProMonthlyUses = 500;

    bool signedOut = false; // no account: the widget asks to sign in
    bool signingIn = false; // a sign-in is running: the pill shows the busy dot (signedOut is set too)
    bool signedIn = false;  // an account is signed in, whether or not its limit is known yet
    /** The signed-in account's email, empty when it sent none. */
    juce::String email;
    bool known = false; // a signed-in account whose limit and count are known
    int used = 0;
    int limit = 0;
    int left = 0;
    bool pro = false;
    /** The server's usage period start for this month, `YYYY-MM-01` (UTC); empty when it sent none. */
    juce::String periodStartIso;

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

    static UsageSummary signedOutSummary() {
        UsageSummary summary;
        summary.signedOut = true;
        return summary;
    }

    /** Every use is spent: 30 of 30 on Free, 500 of 500 on Pro. */
    bool atLimit() const { return known && left <= 0; }
    /** The used part of the month, 0 to 1. */
    float usedFraction() const {
        return known ? juce::jlimit(0.0f, 1.0f, (float)used / (float)std::max(1, limit)) : 0.0f;
    }

    /** "760 of 1000 left this month", empty until known. */
    juce::String sentence() const {
        return known ? juce::String(left) + " of " + juce::String(limit) + " left this month" : juce::String();
    }

    /** The widget's tooltip: "7 of 30 uses used this month, 23 left"; the signed-out one asks to sign in. */
    juce::String tooltip() const {
        if (signingIn)
            return "Signing in...";
        if (signedIn && !known)
            return "Signed in. Your uses are not loaded yet";
        if (signedOut)
            return "You are signed out. Sign in to use Synthy; a free account has " + juce::String(kFreeMonthlyUses) +
                   " uses a month.";
        return known ? juce::String(used) + " of " + juce::String(limit) + " uses used this month, " +
                           juce::String(left) + " left"
                     : juce::String();
    }

    /** The card's first line: "23 of 30 uses left". */
    juce::String headline() const {
        if (!known)
            return signedIn ? juce::String("Signed in") : juce::String();
        return juce::String(left) + " of " + juce::String(limit) + " uses left";
    }

    /** The first day of next month, as "1 Jan 2027", from the server's period start; empty without one. */
    juce::String refillDate() const {
        static const char* const months[] = {"Jan", "Feb", "Mar", "Apr", "May", "Jun",
                                             "Jul", "Aug", "Sep", "Oct", "Nov", "Dec"};
        const int year = periodStartIso.substring(0, 4).getIntValue();
        const int month = periodStartIso.substring(5, 7).getIntValue();
        if (periodStartIso.length() < 7 || periodStartIso[4] != '-' || year < 2000 || month < 1 || month > 12)
            return {};
        const int nextYear = month == 12 ? year + 1 : year;
        return "1 " + juce::String(months[month % 12]) + " " + juce::String(nextYear);
    }

    /** The card's second line: "7 used so far. Free plan, refills on 1 Jan 2027." */
    juce::String detail() const {
        if (!known)
            return signedIn ? juce::String("Your uses are not loaded yet.") : juce::String();
        const auto date = refillDate();
        return juce::String(used) + " used so far. " + (pro ? "Pro" : "Free") + " plan" +
               (date.isEmpty() ? juce::String() : ", refills on " + date) + ".";
    }

    /** The card's third line, the same for everyone. */
    static juce::String costNote() { return "A song uses about 7, a reply uses 1. A request that fails uses nothing."; }

    /** The card's link, Free plans only. */
    static juce::String getProText() { return "Get Pro: " + juce::String(kProMonthlyUses) + " a month"; }

    bool operator==(const UsageSummary& other) const {
        return signedOut == other.signedOut && signingIn == other.signingIn && signedIn == other.signedIn &&
               email == other.email && known == other.known && used == other.used && limit == other.limit &&
               pro == other.pro && periodStartIso == other.periodStartIso;
    }
};

} // namespace synth
