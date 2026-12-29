// AIChatComponentUpgradeTests.cpp -- the chat's notices (signed-out gate and resume, the use limits, Try again, what a
// sign-in or sign-out clears) and how the "Upgrade to Pro" buttons open the Polar checkout with the
// signed-in account's email prefilled (buildUpgradeUrl), and the upsell strip's tooltip wording.
#include "../../../TestWait.h"
#include "../../Accessibility/TabOrderHelpers.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Settings/AccountTestFixture.h"
#include "AI/AccountUsage.h"
#include "AI/UpgradeUrl.h"
#include "AIChatComponentSignInRig.h"
#include "AIChatComponentTestFixture.h"
#include "Auth/InMemoryTokenStore.h"
#include "Branding.h"
#include "PlanRig.h"
#include "SongChatRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"
#include "UI/Assistant/AIChatComponent/AIChatTitleBar.h"
#include "UI/Assistant/AIChatComponent/UsageCard.h"
#include <chrono>

namespace {
juce::String checkoutBase() { return juce::String(synth::branding::kUpgradeUrl); }

synth::AuthClient::HttpResult jsonResult(int status, const juce::String& body) {
    synth::AuthClient::HttpResult result;
    result.httpStatus = status;
    result.body = body;
    return result;
}

// Answers just enough of the account API for a silent sign-in as `email`; every other endpoint
// (entitlement, ...) fails at the transport layer, which sign-in tolerates.
synth::AuthClient::HttpPerformer signedInAs(const juce::String& email) {
    return [email](const juce::String&, const juce::String& url, const juce::StringPairArray&, const juce::String&, int,
                   const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        if (url.endsWith("/v1/auth/token"))
            return jsonResult(200, R"({"access_token":"at","token_type":"Bearer","expires_in":3600,)"
                                   R"("refresh_token":"rt"})");
        if (url.endsWith("/v1/auth/me"))
            return jsonResult(200, "{\"id\":\"u1\",\"email\":" + juce::JSON::toString(email) +
                                       ",\"display_name\":\"T\",\"created_at\":\"2024-01-01\"}");
        synth::AuthClient::HttpResult failed;
        failed.transportFailed = true;
        failed.errorMessage = "not used by this test";
        return failed;
    };
}
} // namespace

TEST(UpgradeUrlTest, EmptyEmailGivesTheBareCheckoutLink) {
    EXPECT_EQ(synth::buildUpgradeUrl({}).toString(true), checkoutBase());
    EXPECT_EQ(synth::buildUpgradeUrl("   ").toString(true), checkoutBase());
}

TEST(UpgradeUrlTest, EmailIsUrlEncodedIntoCustomerEmail) {
    const auto url = synth::buildUpgradeUrl("jane+synth@example.com");
    const juce::String text = url.toString(true);
    EXPECT_TRUE(text.startsWith(checkoutBase() + "?customer_email=")) << text;
    // '+' must be percent-encoded (a bare '+' decodes to a space) and '@' must not break the query.
    EXPECT_TRUE(text.contains("jane%2Bsynth%40example.com")) << text;
    EXPECT_FALSE(text.substring(text.indexOfChar('?')).containsChar('+')) << text;
    EXPECT_EQ(url.getParameterValues()[0], "jane+synth@example.com");
}

TEST_F(AIChatComponentTest, UpsellButtonOpensCheckoutWithSignedInEmail) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    // Declared before chatComponent so it outlives it (the component clears callback slots on it).
    auto tokenStore = std::make_unique<synth::InMemoryTokenStore>();
    tokenStore->save("stored-refresh-token");
    synth::AccountService accountService("http://mock-host:8787", signedInAs("jane+synth@example.com"),
                                         std::move(tokenStore));

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);

    juce::URL openedUrl;
    bool opened = false;
    chatComponent.setUrlOpenerForTesting([&](const juce::URL& url) {
        openedUrl = url;
        opened = true;
    });

    auto* upsell = findDescendantWithText<juce::Button>(&chatComponent, "Upgrade to Pro");
    ASSERT_NE(upsell, nullptr);
    EXPECT_EQ(upsell->getTooltip(), "See the Pro plan: more hosted AI requests and cloud backup of your chat "
                                    "history. Hosted AI is in early access and improves with every update.");

    // No AccountService attached: the bare link.
    upsell->onClick();
    ASSERT_TRUE(opened);
    EXPECT_EQ(openedUrl.toString(true), checkoutBase());

    chatComponent.setAccountService(&accountService);
    accountService.attemptSilentSignIn();
    const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
    while (accountService.getSnapshot().state != synth::AccountState::SignedIn &&
           std::chrono::steady_clock::now() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
    ASSERT_EQ(accountService.getSnapshot().state, synth::AccountState::SignedIn);

    opened = false;
    upsell->onClick();
    ASSERT_TRUE(opened);
    EXPECT_EQ(openedUrl.toString(true), synth::buildUpgradeUrl("jane+synth@example.com").toString(true));
    EXPECT_EQ(openedUrl.getParameterValues()[0], "jane+synth@example.com");
}

// Bug: the requests counter stayed at its sign-in value because the entitlement was re-read only
// after a Quota error. Every finished hosted reply must re-read it.
TEST_F(AIChatComponentTest, EveryFinishedReplyRereadsTheEntitlement) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());

    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);

    auto entitlementFetches = std::make_shared<std::atomic<int>>(0);
    auto performer = [entitlementFetches](const juce::String&, const juce::String& url, const juce::StringPairArray&,
                                          const juce::String&, int,
                                          const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        if (url.endsWith("/v1/auth/token"))
            return jsonResult(200, R"({"access_token":"at","token_type":"Bearer","expires_in":3600,)"
                                   R"("refresh_token":"rt"})");
        if (url.endsWith("/v1/auth/me"))
            return jsonResult(200, R"({"id":"u1","email":"a@b.c","display_name":"T","created_at":"2024-01-01"})");
        if (url.endsWith("/v1/entitlement")) {
            const int used = ++*entitlementFetches;
            return jsonResult(200, R"({"plan":"pro","status":"active","period_end":null,)"
                                   R"("cancel_at_period_end":false,"limits":{"monthly_requests":1000},)"
                                   R"("usage":{"requests_used":)" +
                                       juce::String(used) + R"(,"period_start":"2026-08-01"}})");
        }
        synth::AuthClient::HttpResult failed;
        failed.transportFailed = true;
        return failed;
    };

    auto tokenStore = std::make_unique<synth::InMemoryTokenStore>();
    tokenStore->save("stored-refresh-token");
    synth::AccountService accountService("http://mock-host:8787", performer, std::move(tokenStore));

    synth::AIChatComponent chatComponent(service, props);
    chatComponent.setSize(400, 600);
    chatComponent.setAccountService(&accountService);
    accountService.attemptSilentSignIn();

    const auto waitFor = [](auto predicate) {
        const auto deadline = std::chrono::steady_clock::now() + std::chrono::seconds(10);
        while (!predicate() && std::chrono::steady_clock::now() < deadline)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(10);
        return predicate();
    };
    ASSERT_TRUE(waitFor([&] { return accountService.getSnapshot().entitlementKnown; }));
    const int usedAfterSignIn = accountService.getSnapshot().requestsUsed;

    juce::TextEditor* inputField = nullptr;
    for (auto* child : chatComponent.getChildren())
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            inputField = editor;
    ASSERT_NE(inputField, nullptr);

    inputField->setText("hello");
    chatComponent.triggerSend();

    EXPECT_TRUE(waitFor([&] { return accountService.getSnapshot().requestsUsed > usedAfterSignIn; }))
        << "the used-requests count never moved after a successful reply";
}

using namespace song_chat_rig;

namespace {

using Kind = synth::ChatNotice::Kind;
using ErrorKind = synth::AIProvider::AIErrorKind;

struct NoticeRig : SongRig {
    explicit NoticeRig(const juce::String& plan = "free", int used = 7, int limit = 30) {
        server.plan = plan;
        server.requestsUsed = used;
        server.monthlyLimit = limit;
        auto owned = std::make_unique<synth::InMemoryTokenStore>();
        tokens = owned.get();
        account =
            std::make_unique<synth::AccountService>("http://mock-host:8787", server.performer(), std::move(owned));
        chat->setAccountService(account.get());
        chat->signInStarter = [this] { ++signInPresses; };
        chat->setUrlOpenerForTesting([this](const juce::URL& url) { opened.add(url.toString(false)); });
        chat->onLeaveFeedback = [this] { ++feedbackPresses; };
    }
    ~NoticeRig() { chat->setAccountService(nullptr); }

    // A press posts its click, then the handler, then the provider's answer: drain the queue once for each link.
    static void settle() {
        for (int turn = 0; turn < 5; ++turn)
            synth::test::flushMessageQueue();
    }
    void signIn() {
        tokens->save("stored-refresh-token");
        account->attemptSilentSignIn();
        EXPECT_TRUE(account_test::waitUntil([this] { return account->getSnapshot().entitlementKnown; }));
        pump();
    }
    void signOut() {
        account->signOut();
        EXPECT_TRUE(
            account_test::waitUntil([this] { return account->getSnapshot().state == synth::AccountState::SignedOut; }));
        settle();
    }
    void failWith(ErrorKind kind, int status = 0) {
        provider->failure = {kind, "Error: the server said no"};
        provider->failure.httpStatus = status;
    }
    void press(juce::Button& button) {
        button.triggerClick();
        settle();
    }
    // The newest notice of `kind`, or null.
    synth::AIChatNotice* notice(Kind kind) {
        for (size_t i = chat->getMessageCountForTesting(); i-- > 0;)
            if (auto* view = chat->noticeViewForTesting(i); view != nullptr && view->notice().kind == kind)
                return view;
        return nullptr;
    }
    int buildsSent() const {
        return (int)std::count(provider->routes.begin(), provider->routes.end(), juce::String("/v1/song/build"));
    }
    int userBubbles(const juce::String& text) {
        int n = 0;
        for (size_t i = 0; i < chat->getMessageCountForTesting(); ++i)
            n += chat->getMessageTextForTesting(i) == text ? 1 : 0;
        return n;
    }
    // A plan card made while signed in, then the account signed out.
    void planThenSignOut() {
        signIn();
        send("make me a dark drum and bass song");
        ASSERT_NE(planCard(), nullptr);
        signOut();
        ASSERT_NE(planCard(), nullptr);
    }

    account_test::FakeAccountServer server;
    synth::InMemoryTokenStore* tokens = nullptr;
    std::unique_ptr<synth::AccountService> account;
    int signInPresses = 0, feedbackPresses = 0;
    juce::StringArray opened;
};

const char* const kRequest = "make the bass darker";

} // namespace

TEST_F(AIChatComponentTest, BuildWhileSignedOutAsksToSignInAndSendsNothing) {
    NoticeRig rig;
    rig.planThenSignOut();
    EXPECT_EQ(rig.planCard()->buildButtonText(), "Sign in to create");
    EXPECT_EQ(rig.planCard()->signInCostForTesting(), "Uses 5");
    EXPECT_TRUE(rig.planCard()->noticeTextForTesting().startsWith("Your request waits here."));
    const auto routes = rig.provider->routes.size();
    rig.press(rig.planCard()->buildButtonForTesting());
    EXPECT_EQ(rig.provider->routes.size(), routes) << "nothing is sent while signed out";
    EXPECT_EQ(rig.signInPresses, 1);
}

TEST_F(AIChatComponentTest, SigningInBuildsThePressedCardAfterASignedInLine) {
    NoticeRig rig;
    rig.planThenSignOut();
    rig.press(rig.planCard()->buildButtonForTesting());
    rig.signIn();
    EXPECT_TRUE(synth::test::waitUntil([&] { return rig.buildCard() != nullptr; }));
    EXPECT_EQ(rig.buildsSent(), 1);
    ASSERT_NE(rig.notice(Kind::signedInLine), nullptr);
    EXPECT_EQ(rig.notice(Kind::signedInLine)->allTextForTesting(), "Signed in. Picking up where you left off.");
}

TEST_F(AIChatComponentTest, SigningInLeavesACardThatWasNotPressedAlone) {
    NoticeRig rig;
    rig.planThenSignOut();
    rig.signIn();
    EXPECT_EQ(rig.buildsSent(), 0);
    EXPECT_EQ(rig.notice(Kind::signedInLine), nullptr);
}

TEST_F(AIChatComponentTest, ANewChatForgetsTheRequestThatWaitedForASignIn) {
    NoticeRig rig;
    rig.send("make me a dark drum and bass song");
    ASSERT_NE(rig.notice(Kind::signInRequest), nullptr);
    rig.chat->simulateNewChatForTesting();
    rig.signIn();
    EXPECT_TRUE(rig.provider->routes.empty());
}

TEST_F(AIChatComponentTest, FreeLimitKeepsTheMessageAndSendsItOnceWhenUsesReturn) {
    NoticeRig rig("free", 30, 30);
    rig.signIn();
    rig.failWith(ErrorKind::Quota, 429);
    rig.send(kRequest);
    auto* view = rig.notice(Kind::quotaFree);
    ASSERT_NE(view, nullptr);
    const auto text = view->allTextForTesting();
    EXPECT_TRUE(text.contains("You have used this month's 30 uses")) << text;
    EXPECT_TRUE(text.contains("They refill on 1 Jan 2027. With Pro you get 500 a month, and this message goes through "
                              "right away."))
        << text;
    EXPECT_TRUE(text.contains("This try used nothing. Your message is kept.")) << text;
    EXPECT_FALSE(view->secondaryButtonForTesting().isEnabled());
    rig.press(view->primaryButtonForTesting());
    EXPECT_EQ(rig.opened.size(), 1);

    rig.provider->failure = {};
    rig.server.requestsUsed = 0;
    rig.account->refreshEntitlement();
    ASSERT_TRUE(synth::test::waitUntil([&] {
        auto* now = rig.notice(Kind::quotaFree);
        return now != nullptr && now->secondaryButtonForTesting().isEnabled();
    }));
    const auto calls = rig.provider->capabilityCalls.size();
    rig.press(rig.notice(Kind::quotaFree)->secondaryButtonForTesting());
    EXPECT_EQ(rig.provider->capabilityCalls.size(), calls + 1);
    EXPECT_EQ(rig.notice(Kind::quotaFree), nullptr);
    EXPECT_EQ(rig.userBubbles(kRequest), 1);
}

TEST_F(AIChatComponentTest, ProLimitOffersFeedbackAndEmailAndShowsExtraUsageAsText) {
    NoticeRig rig("pro", 500, 500);
    rig.signIn();
    rig.failWith(ErrorKind::Quota, 429);
    rig.send(kRequest);
    auto* view = rig.notice(Kind::quotaPro);
    ASSERT_NE(view, nullptr);
    const auto text = view->allTextForTesting();
    EXPECT_TRUE(text.contains("You have used all 500 Pro uses this month")) << text;
    EXPECT_TRUE(text.contains("We do not offer more than 500 yet. Tell us you need more and we will open bigger plans "
                              "sooner. Your uses refill on 1 Jan 2027."))
        << text;
    EXPECT_TRUE(text.contains("Extra usage")) << text;
    EXPECT_TRUE(text.contains("Coming soon")) << text;
    EXPECT_FALSE(view->extraUsageForTesting().getWantsKeyboardFocus()) << "no tab stop";
    int buttons = 0;
    for (auto* child : view->getChildren())
        buttons += dynamic_cast<juce::Button*>(child) != nullptr ? 1 : 0;
    EXPECT_EQ(buttons, 2) << "Extra usage has no button";
    EXPECT_FALSE(view->primaryButtonForTesting().getTooltip().isEmpty());
    EXPECT_FALSE(view->secondaryButtonForTesting().getTooltip().isEmpty());

    rig.press(view->primaryButtonForTesting());
    EXPECT_EQ(rig.feedbackPresses, 1);
    rig.press(rig.notice(Kind::quotaPro)->secondaryButtonForTesting());
    EXPECT_EQ(rig.opened.joinIntoString(","), "mailto:" + juce::String(synth::branding::kSupportEmail));
}

TEST_F(AIChatComponentTest, ReturnOnTryAgainResendsOnceAndTheReplyReplacesTheNotice) {
    NoticeRig rig;
    rig.signIn();
    rig.failWith(ErrorKind::Server, 500);
    rig.send(kRequest);
    auto* view = rig.notice(Kind::failed);
    ASSERT_NE(view, nullptr);
    const auto text = view->allTextForTesting();
    EXPECT_TRUE(text.contains("That request did not go through")) << text;
    EXPECT_TRUE(text.contains("Synthy could not reach the server. Nothing was spent, so try again when you are ready."))
        << text;
    EXPECT_TRUE(text.contains("The server answered with error 500")) << text;

    rig.provider->failure = {};
    const auto calls = rig.provider->capabilityCalls.size();
    EXPECT_TRUE(static_cast<juce::Component&>(view->primaryButtonForTesting())
                    .keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    synth::test::waitUntil([&] { return rig.notice(Kind::failed) == nullptr; });
    EXPECT_EQ(rig.provider->capabilityCalls.size(), calls + 1);
    EXPECT_EQ(rig.notice(Kind::failed), nullptr);
    EXPECT_EQ(rig.userBubbles(kRequest), 1);
    EXPECT_FALSE(juce::JSON::toString(rig.chat->buildChatExportForTesting()).contains("did not go through"));
}

TEST_F(AIChatComponentTest, ATryAgainThatFailsAgainLeavesOneNotice) {
    NoticeRig rig;
    rig.signIn();
    rig.failWith(ErrorKind::Network);
    rig.send(kRequest);
    ASSERT_NE(rig.notice(Kind::failed), nullptr);
    rig.press(rig.notice(Kind::failed)->primaryButtonForTesting());
    ASSERT_NE(rig.notice(Kind::failed), nullptr);
    EXPECT_TRUE(rig.notice(Kind::failed)->primaryButtonForTesting().isEnabled());
    EXPECT_EQ(rig.chat->getMessageCountForTesting(), 2u) << "the request and one notice";
}

TEST_F(AIChatComponentTest, ASignedOutFailureSaysSignInToContinueAndResendsOnceAfterSignIn) {
    NoticeRig rig;
    rig.signIn();
    rig.failWith(ErrorKind::Auth, 401);
    rig.send(kRequest);
    ASSERT_NE(rig.notice(Kind::signInContinue), nullptr);
    EXPECT_TRUE(rig.notice(Kind::signInContinue)->allTextForTesting().contains("Sign in to continue"));
    rig.signOut();
    ASSERT_NE(rig.notice(Kind::signInContinue), nullptr) << "signing out keeps what waits for a sign-in";
    rig.provider->failure = {};
    const auto calls = rig.provider->capabilityCalls.size();
    rig.signIn();
    EXPECT_EQ(rig.provider->capabilityCalls.size(), calls + 1);
    EXPECT_EQ(rig.notice(Kind::signInContinue), nullptr);
}

TEST_F(AIChatComponentTest, AFailureRightAfterSignInLeavesAnEnabledTryAgain) {
    NoticeRig rig;
    rig.send("make me a dark drum and bass song");
    ASSERT_NE(rig.notice(Kind::signInRequest), nullptr);
    rig.failWith(ErrorKind::Network);
    rig.signIn();
    auto* view = rig.notice(Kind::failed);
    ASSERT_NE(view, nullptr) << "the request sent after sign-in fails and shows its notice";
    EXPECT_TRUE(view->primaryButtonForTesting().isEnabled()) << "Try again is usable right after sign-in";
    rig.provider->failure = {};
    const auto routes = rig.provider->routes.size();
    rig.press(view->primaryButtonForTesting());
    synth::test::waitUntil([&] { return rig.notice(Kind::failed) == nullptr; });
    EXPECT_EQ(rig.provider->routes.size(), routes + 1) << "Try again sends the waiting song request once";
    EXPECT_EQ(rig.notice(Kind::failed), nullptr);
}

// Regression test for FRO2504: an error stayed in the chat after the account changed.
TEST_F(AIChatComponentTest, ASignInOrSignOutClearsEveryErrorNoticeAndCardError) {
    for (const auto kind : {ErrorKind::Network, ErrorKind::Quota}) {
        NoticeRig rig;
        rig.signIn();
        rig.failWith(kind);
        rig.send(kRequest);
        ASSERT_EQ(rig.chat->getMessageCountForTesting(), 2u);
        rig.signOut();
        EXPECT_EQ(rig.chat->getMessageCountForTesting(), 1u) << "signed out: " << (int)kind;
        // The other direction: an error met while signed out goes at the sign-in.
        rig.send(kRequest);
        ASSERT_EQ(rig.chat->getMessageCountForTesting(), 3u);
        rig.signIn();
        EXPECT_EQ(rig.chat->getMessageCountForTesting(), 2u) << "signed in: " << (int)kind;
    }
    NoticeRig rig;
    rig.signIn();
    rig.send("make me a dark drum and bass song");
    ASSERT_NE(rig.planCard(), nullptr);
    auto session = rig.chat->getLastSongSessionForTesting();
    for (const bool signingOut : {true, false}) {
        session->notice = "The plan timed out.";
        session->noticeIsError = true;
        signingOut ? rig.signOut() : rig.signIn();
        EXPECT_TRUE(session->notice.isEmpty()) << "card error, signing out: " << signingOut;
    }
}

// The keyboard's own traversal: the notice's buttons are its only stops, and Extra usage is none.
TEST_F(AIChatComponentTest, TabGoesThroughTheNoticeButtonsAndNothingElse) {
    for (const bool pro : {true, false}) {
        NoticeRig rig(pro ? "pro" : "free", pro ? 500 : 30, pro ? 500 : 30);
        rig.signIn();
        rig.failWith(ErrorKind::Quota, 429);
        rig.send(kRequest);
        auto* view = rig.notice(pro ? Kind::quotaPro : Kind::quotaFree);
        ASSERT_NE(view, nullptr);
        std::vector<juce::Component*> expected{&view->primaryButtonForTesting()};
        if (pro)
            expected.push_back(&view->secondaryButtonForTesting()); // Free's Send again is off until uses return
        const auto stops = juce::KeyboardFocusTraverser().getAllComponents(view);
        EXPECT_EQ(stops, expected) << "pro: " << pro;
    }
}

// Where sign-in, Upgrade, the email and Sign out sit in the AI panel: one Sign in control (the title bar's pill), the
// Upgrade link in the Use Knowledge row, the email and Sign out in the pie's card, no model box in hosted mode.

namespace {

juce::Component* byId(juce::Component& root, const juce::String& id) {
    if (root.getComponentID() == id)
        return &root;
    for (auto* child : root.getChildren())
        if (auto* found = byId(*child, id))
            return found;
    return nullptr;
}

int signInControls(juce::Component& c) {
    int n = 0;
    if (auto* button = dynamic_cast<juce::Button*>(&c))
        n += button->isVisible() && (button->getButtonText() == "Sign in" || button->getTitle() == "Sign in") ? 1 : 0;
    for (auto* child : c.getChildren())
        if (child->isVisible())
            n += signInControls(*child);
    return n;
}

std::unique_ptr<synth::InMemoryTokenStore> storedToken(bool signedIn) {
    auto store = std::make_unique<synth::InMemoryTokenStore>();
    if (signedIn)
        store->save("stored");
    return store;
}

struct PanelRig : plan_rig::PlanRig {
    explicit PanelRig(const juce::String& plan = {}, bool hosted = true)
        : PlanRig(hosted)
        , account("http://mock-host:8787", ai_chat_sign_in::makeSignInPerformer(plan.isEmpty() ? "free" : plan),
                  storedToken(plan.isNotEmpty())) {
        chat->setSize(300, 700);
        chat->setAccountService(&account);
        if (plan.isNotEmpty())
            ai_chat_sign_in::signInWithPlan(account, plan);
        chat->resized();
    }
    ~PanelRig() { chat->setAccountService(nullptr); }
    juce::Component& get(const juce::String& id) {
        auto* c = byId(*chat, id);
        jassert(c != nullptr);
        return *c;
    }
    synth::AccountService account;
};

} // namespace

TEST_F(AIChatComponentTest, SignedOutThePanelHasOneSignInControl) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig;
    EXPECT_EQ(signInControls(*rig.chat), 1);
}

TEST_F(AIChatComponentTest, UpgradeSitsInTheUseKnowledgeRowAndTabsBetweenTheTitleBarAndTheSwitch) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig;
    auto& upgrade = rig.get("aiUpgradeLink");
    auto& toggle = rig.get("aiKnowledgeSongSwitch");
    ASSERT_TRUE(upgrade.isVisible());
    EXPECT_EQ(upgrade.getBounds().getCentreY(), toggle.getBounds().getCentreY()) << "the same row";
    EXPECT_LE(upgrade.getRight(), toggle.getX());
    EXPECT_TRUE(upgrade.getWantsKeyboardFocus());

    const auto walk = synth::test::walkTabOrder(*rig.chat);
    const auto at = [&](juce::Component& c) {
        return std::find(walk.forward.begin(), walk.forward.end(), &c) - walk.forward.begin();
    };
    EXPECT_LT(at(rig.chat->getTitleBar().knowledgeButton()), at(upgrade));
    EXPECT_LT(at(upgrade), at(toggle));
    EXPECT_LT(at(toggle), (long)walk.forward.size());
}

TEST_F(AIChatComponentTest, SignedInFreeKeepsUpgradeAndTheCardHoldsTheEmailAndSignOut) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig("free");
    EXPECT_TRUE(rig.get("aiUpgradeLink").isVisible());
    EXPECT_EQ(signInControls(*rig.chat), 0);
    const auto summary = synth::usageSummaryOf(rig.account.getSnapshot());
    bool signedOut = false;
    synth::UsageCard card(summary, [] {}, [&] { signedOut = true; });
    EXPECT_EQ(card.accountText(), "jane@example.com");
    ASSERT_NE(card.signOutButton(), nullptr);
    EXPECT_TRUE(card.signOutButton()->getWantsKeyboardFocus());
    EXPECT_EQ(card.signOutButton()->getTitle(), "Sign out");
    EXPECT_TRUE(card.getLocalBounds().contains(card.signOutButton()->getBounds()));
    card.signOutButton()->onClick();
    EXPECT_TRUE(signedOut);
}

TEST_F(AIChatComponentTest, ASignedInAccountWithNoKnownLimitStillHasTheCardToSignOutFrom) {
    synth::UsageSummary summary;
    summary.signedIn = true;
    synth::UsageCard card(summary, [] {}, [] {});
    EXPECT_NE(card.signOutButton(), nullptr);
    synth::UsageWidget widget;
    widget.setSummary(summary);
    EXPECT_TRUE(widget.isVisible());
}

TEST_F(AIChatComponentTest, AProPlanShowsNoUpgrade) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig rig("pro");
    EXPECT_FALSE(rig.get("aiUpgradeLink").isVisible());
}

TEST_F(AIChatComponentTest, HostedModeHasNoModelBoxAndSaysItInTheGreeting) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    PanelRig hosted({}, true);
    auto& line = hosted.get("chatPrivacyLine");
    EXPECT_TRUE(line.isVisible());
    EXPECT_EQ(line.getParentComponent()->getComponentID(), "chatEmptyState");
    juce::ComboBox* picker = nullptr;
    for (auto* c : hosted.chat->getChildren())
        if (auto* box = dynamic_cast<juce::ComboBox*>(c))
            picker = box;
    ASSERT_NE(picker, nullptr);
    EXPECT_FALSE(picker->isVisible());

    PanelRig local({}, false);
    EXPECT_FALSE(local.get("chatPrivacyLine").isVisible());
    for (auto* c : local.chat->getChildren())
        if (auto* box = dynamic_cast<juce::ComboBox*>(c))
            EXPECT_TRUE(box->isVisible());
}

TEST_F(AIChatComponentTest, AUsedUpTrialAsksToSignInAndSendsTheSameRequestOnceAfter) {
    NoticeRig rig;
    rig.failWith(ErrorKind::TrialExhausted, 402);
    rig.send(kRequest);
    auto* notice = rig.notice(Kind::signInContinue);
    ASSERT_NE(notice, nullptr);
    EXPECT_EQ(notice->primaryButtonForTesting().getButtonText(), "Sign in");
    EXPECT_EQ(notice->notice().smallText(), "the server said no Your request is sent again once you are signed in.");
    EXPECT_EQ(rig.userBubbles(kRequest), 1);
    rig.press(notice->primaryButtonForTesting());
    EXPECT_EQ(rig.signInPresses, 1);

    const auto sent = rig.provider->capabilityCalls.size();
    rig.provider->failure = {};
    rig.signIn();
    EXPECT_EQ(rig.provider->capabilityCalls.size(), sent + 1);
    EXPECT_EQ(rig.userBubbles(kRequest), 1) << "the resend adds no second bubble";
    EXPECT_EQ(rig.notice(Kind::signInContinue), nullptr);
}

TEST_F(AIChatComponentTest, ARequestResentAfterATrialSignInKeepsTheCardItRepliedTo) {
    NoticeRig rig;
    rig.send(kRequest);
    auto& reply = rig.chat->cardReplyForTesting();
    const auto card = reply.idAt(rig.chat->getMessageCountForTesting() - 1);
    rig.failWith(ErrorKind::TrialExhausted, 402);
    reply.begin(card);
    rig.send("make it darker still");
    ASSERT_NE(rig.notice(Kind::signInContinue), nullptr);
    const auto sent = rig.provider->capabilityPrompts.size();
    rig.provider->failure = {};
    rig.signIn();
    ASSERT_EQ(rig.provider->capabilityPrompts.size(), sent + 1);
    EXPECT_TRUE(rig.provider->capabilityPrompts[sent].startsWith("[Reply to earlier card: "))
        << rig.provider->capabilityPrompts[sent];
}

TEST_F(AIChatComponentTest, TryAgainSendsOnceWithNoSecondBubble) {
    NoticeRig rig;
    rig.failWith(ErrorKind::Network);
    rig.send(kRequest);
    auto* notice = rig.notice(Kind::failed);
    ASSERT_NE(notice, nullptr);
    const auto sent = rig.provider->capabilityCalls.size();
    rig.provider->failure = {};
    rig.press(notice->primaryButtonForTesting());
    EXPECT_EQ(rig.provider->capabilityCalls.size(), sent + 1);
    EXPECT_EQ(rig.userBubbles(kRequest), 1);
}

// Signed out, another build could only fail again: Build again asks to sign in first and sends nothing.
TEST_F(AIChatComponentTest, BuildAgainWhileSignedOutAsksToSignInAndSendsNothing) {
    NoticeRig rig;
    rig.planThenSignOut();
    rig.signIn();
    rig.planCard()->pressBuildForTesting();
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.buildCard() != nullptr; }));
    rig.signOut();
    synth::AIProvider::AIResponse used;
    used.error = {ErrorKind::TrialExhausted, "Error: the server said no"};
    auto finished = std::move(rig.provider->onFinished);
    rig.provider->onFinished = nullptr;
    finished(used);
    NoticeRig::settle();
    ASSERT_NE(rig.buildCard(), nullptr);
    ASSERT_TRUE(rig.buildCard()->buildAgainShownForTesting());
    rig.press(rig.buildCard()->buildAgainButtonForTesting());
    EXPECT_EQ(rig.signInPresses, 1);
    EXPECT_EQ(rig.buildsSent(), 1);
    ASSERT_NE(rig.planCard(), nullptr);
    EXPECT_EQ(rig.planCard()->buildButtonText(), "Sign in to create");
}

TEST_F(AIChatComponentTest, ATrialThatRanOutWhilePlanningAgainSaysToSignIn) {
    NoticeRig rig;
    rig.planThenSignOut();
    rig.failWith(ErrorKind::TrialExhausted, 402);
    rig.planCard()->chooseForTesting(2, rig.chat->getLastSongSessionForTesting()->detailIndex);
    NoticeRig::settle();
    const auto session = rig.chat->getLastSongSessionForTesting();
    EXPECT_EQ(session->notice, "Your free trial is used up. Sign in to update the plan.");
    EXPECT_TRUE(session->needsSignIn);
    EXPECT_EQ(rig.planCard()->buildButtonText(), "Sign in to create");
}
