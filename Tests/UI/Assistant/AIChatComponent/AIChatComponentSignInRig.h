#pragma once

// AIChatComponentSignInRig.h -- signs an AccountService in against a stubbed auth server, for the AI chat tests that
// need a Free or Pro account (History backend choice, the downgrade strip, how fast the History list opens).
// Same idiom as PlanBadgeTests.cpp's FakeAuthServer.
#include "AI/AccountService.h"
#include <chrono>
#include <gtest/gtest.h>
#include <juce_events/juce_events.h>

namespace ai_chat_sign_in {

// Same idiom as PlanBadgeTests.cpp's FakeAuthServer — routes AuthClient's /v1/auth/token,
// /v1/auth/me, /v1/entitlement calls by URL suffix, enough for AccountService::completeSignIn().
inline synth::AuthClient::HttpResult makeStatus(int status, const juce::String& body) {
    synth::AuthClient::HttpResult result;
    result.httpStatus = status;
    result.body = body;
    return result;
}

inline synth::AuthClient::HttpResult makeTransportFailure() {
    synth::AuthClient::HttpResult result;
    result.transportFailed = true;
    result.errorMessage = "offline";
    return result;
}

inline synth::AuthClient::HttpResult makeMeSuccess() {
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("id", "user-1");
    obj->setProperty("email", "jane@example.com");
    obj->setProperty("display_name", "Jane");
    obj->setProperty("created_at", "2024-01-01");
    return makeStatus(200, juce::JSON::toString(juce::var(obj.get())));
}

inline synth::AuthClient::HttpResult makeEntitlementSuccess(const juce::String& plan) {
    juce::DynamicObject::Ptr usage = new juce::DynamicObject();
    usage->setProperty("requests_used", 0);
    usage->setProperty("period_start", "2026-08-01");
    juce::DynamicObject::Ptr limits = new juce::DynamicObject();
    limits->setProperty("monthly_requests", 1000);
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("plan", plan);
    obj->setProperty("status", "active");
    obj->setProperty("period_end", juce::var());
    obj->setProperty("cancel_at_period_end", false);
    obj->setProperty("limits", juce::var(limits.get()));
    obj->setProperty("usage", juce::var(usage.get()));
    return makeStatus(200, juce::JSON::toString(juce::var(obj.get())));
}

inline synth::AuthClient::HttpResult makeTokenSuccess() {
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("access_token", "at1");
    obj->setProperty("token_type", "Bearer");
    obj->setProperty("expires_in", 3600);
    obj->setProperty("refresh_token", "rt1");
    return makeStatus(200, juce::JSON::toString(juce::var(obj.get())));
}

inline synth::AuthClient::HttpPerformer makeSignInPerformer(const juce::String& plan) {
    return [plan](const juce::String&, const juce::String& url, const juce::StringPairArray&, const juce::String&, int,
                  const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        if (url.endsWith("/v1/auth/token"))
            return makeTokenSuccess();
        if (url.endsWith("/v1/auth/me"))
            return makeMeSuccess();
        if (url.endsWith("/v1/entitlement"))
            return makeEntitlementSuccess(plan);
        return makeTransportFailure();
    };
}

template <typename Predicate>
bool waitUntil(Predicate predicate, std::chrono::milliseconds timeout = std::chrono::milliseconds{10000}) {
    const auto deadline = std::chrono::steady_clock::now() + timeout;
    do {
        if (predicate())
            return true;
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    } while (std::chrono::steady_clock::now() < deadline);
    return predicate();
}

// Signs `service` in (device-code-free: reuses the refresh-token grant, same as
// PlanBadgeTests.cpp) against `plan`, and blocks (via waitUntil) until entitlementKnown.
inline void signInWithPlan(synth::AccountService& service, const juce::String& plan) {
    service.attemptSilentSignIn();
    ASSERT_TRUE(waitUntil([&] { return service.getSnapshot().entitlementKnown; }));
    ASSERT_EQ(service.getSnapshot().plan.toLowerCase(), plan.toLowerCase());
    // publishSnapshot() updates the shared snapshot (what entitlementKnown above just observed)
    // synchronously on the worker thread, UNDER LOCK, but dispatches onStateChanged (which is what
    // actually drives AIChatComponent::updateUpsellStrip()/updateDowngradeStrip()) via a SEPARATE
    // MessageManager::callAsync — so entitlementKnown can flip true one dispatch-loop pump before
    // that callAsync is actually processed. Pump a bit more to flush it before asserting on
    // anything that callback updates.
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);
}

} // namespace ai_chat_sign_in
