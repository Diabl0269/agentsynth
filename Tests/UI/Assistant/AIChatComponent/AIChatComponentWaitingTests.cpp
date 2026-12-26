// AIChatComponentWaitingTests.cpp -- onWaitingChanged tells the host when a request goes out (true)
// and when it ends by reply or cancel (false), so the AI toolbar button can show the assistant working.
#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AI/AccountUsage.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"
#include "UI/Assistant/AIChatComponent/SongPlanCard.h"
#include "UI/Assistant/AIChatComponent/SpinnerDot.h"
#include "UI/Assistant/AIChatComponent/ThinkingDots.h"
#include "UI/Assistant/AIChatComponent/UsageWidget.h"

namespace {
juce::TextEditor* findInput(synth::AIChatComponent& chat) {
    juce::TextEditor* input = nullptr;
    for (auto* child : chat.getChildren())
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            input = editor;
    return input;
}

void configureProps(juce::ApplicationProperties& props) {
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
}
} // namespace

TEST(AIChatWaitingCallbackTest, FiresTrueOnSendAndFalseOnReply) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    auto owned = std::make_unique<DeferredPromptProvider>();
    auto* provider = owned.get();
    service.setProvider(std::move(owned));
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);
    std::vector<bool> seen;
    chat.onWaitingChanged = [&](bool waiting) { seen.push_back(waiting); };

    auto* input = findInput(chat);
    ASSERT_NE(input, nullptr);
    input->setText("hello");
    chat.triggerSend();
    ASSERT_EQ(seen.size(), 1u);
    EXPECT_TRUE(seen[0]);

    synth::test::flushMessageQueue();
    synth::AIProvider::AIResponse response;
    response.success = true;
    response.content = "Hi there.";
    provider->resolvePrompt(response);
    synth::test::waitUntil([&] { return (seen.size()) == (2u); });
    ASSERT_EQ(seen.size(), 2u);
    EXPECT_FALSE(seen[1]);
}

TEST(AIChatWaitingCallbackTest, FiresFalseOnCancelAndOnlyOnce) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);
    std::vector<bool> seen;
    chat.onWaitingChanged = [&](bool waiting) { seen.push_back(waiting); };

    findInput(chat)->setText("hello");
    chat.triggerSend();
    synth::test::flushMessageQueue();
    chat.simulateCancelClick();
    chat.simulateEscapeKey(); // nothing is waiting any more: no second call
    ASSERT_EQ(seen.size(), 2u);
    EXPECT_TRUE(seen[0]);
    EXPECT_FALSE(seen[1]);
    EXPECT_FALSE(chat.isWaiting());
}

// Cancel and the spinner fade in with a request and out when it ends, and are hidden only after the fade.
TEST(AIChatWaitingFadeTest, CancelAndSpinnerFadeInAndOut) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    juce::TextButton* cancel = nullptr;
    for (auto* child : chat.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->getButtonText() == "Cancel")
            cancel = b;
    ASSERT_NE(cancel, nullptr);

    FadeAnimateGuard guard;
    findInput(chat)->setText("hello");
    chat.triggerSend();
    EXPECT_TRUE(cancel->isVisible());
    EXPECT_FLOAT_EQ(cancel->getAlpha(), 0.0f) << "fades in, no pop";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(cancel->getAlpha(), 1.0f);
    EXPECT_TRUE(chat.isCancelVisible());

    chat.simulateCancelClick();
    EXPECT_FALSE(chat.isCancelVisible()) << "logically gone at once";
    EXPECT_TRUE(cancel->isVisible()) << "but on screen until the fade ends";
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(cancel->getAlpha(), 0.5f, 0.01f);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(cancel->isVisible());
}

TEST(AIChatWaitingFadeTest, CancelHidesAtOnceWhenAnimationsAreOff) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    FadeAnimateGuard guard(synth::ui::AnimationMode::off);
    findInput(chat)->setText("hello");
    chat.triggerSend();
    EXPECT_TRUE(chat.isCancelVisible());
    chat.simulateCancelClick();
    EXPECT_FALSE(chat.isCancelVisible());
    for (auto* child : chat.getChildren())
        if (auto* b = dynamic_cast<juce::TextButton*>(child); b != nullptr && b->getButtonText() == "Cancel") {
            EXPECT_FALSE(b->isVisible());
            EXPECT_FLOAT_EQ(b->getAlpha(), 1.0f);
        }
}

namespace {
juce::TextButton* findSend(synth::AIChatComponent& chat) {
    for (auto* child : chat.getChildren())
        if (auto* button = dynamic_cast<juce::TextButton*>(child);
            button != nullptr && button->getButtonText() == "Send")
            return button;
    return nullptr;
}
} // namespace

TEST(AIChatProjectLoadingTest, SendWaitsForAProjectToFinishLoading) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);
    auto* send = findSend(chat);
    auto* input = findInput(chat);
    ASSERT_NE(send, nullptr);
    ASSERT_NE(input, nullptr);
    const auto normalTip = send->getTooltip();
    ASSERT_TRUE(send->isEnabled());

    int sent = 0;
    chat.onMessageSent = [&] { ++sent; };
    chat.setProjectLoading(true);
    EXPECT_FALSE(send->isEnabled());
    EXPECT_EQ(send->getTooltip(), "Available once the project has finished loading");
    EXPECT_FALSE(send->getButtonText().isEmpty()) << "keeps its title for screen readers";
    input->setText("hello");
    chat.triggerSend(); // what Enter in the input does
    EXPECT_EQ(sent, 0);
    EXPECT_EQ(input->getText(), "hello") << "the typed message is kept";
    EXPECT_FALSE(chat.isWaiting());

    chat.setProjectLoading(false);
    EXPECT_TRUE(send->isEnabled());
    EXPECT_EQ(send->getTooltip(), normalTip);
    chat.triggerSend();
    EXPECT_EQ(sent, 1);
    EXPECT_TRUE(chat.isWaiting());
    EXPECT_FALSE(send->isEnabled()) << "disabled while the request is out";
    chat.setProjectLoading(true);
    chat.setProjectLoading(false);
    EXPECT_FALSE(send->isEnabled()) << "a finished load does not re-enable Send behind a request in flight";
}

// While the assistant thinks, the chat itself shows a spinner beside the "AI is thinking" line (not only the toolbar
// button and the input row), fades it in, and drops it when the reply arrives.
TEST(AIChatWaitingFadeTest, TheChatShowsASpinnerBesideTheThinkingLineUntilTheReplyArrives) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    auto owned = std::make_unique<DeferredPromptProvider>();
    auto* provider = owned.get();
    service.setProvider(std::move(owned));
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);
    EXPECT_EQ(chat.getWaitingSpinnerForTesting(), nullptr) << "nothing spins before a request";

    FadeAnimateGuard guard;
    findInput(chat)->setText("hello");
    chat.triggerSend();
    auto* spinner = chat.getWaitingSpinnerForTesting();
    auto* line = chat.getWaitingLabelForTesting();
    ASSERT_NE(spinner, nullptr);
    ASSERT_NE(line, nullptr);
    EXPECT_EQ(spinner->getParentComponent(), line->getParentComponent()) << "inside the message list";
    EXPECT_TRUE(spinner->isVisible());
    EXPECT_FLOAT_EQ(spinner->getAlpha(), 0.0f) << "fades in, no pop";
    EXPECT_FLOAT_EQ(line->getAlpha(), 0.0f);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(spinner->getAlpha(), 1.0f);
    EXPECT_LE(spinner->getRight(), line->getX()) << "the dot sits left of the line";
    EXPECT_GE(spinner->getY(), line->getY());
    EXPECT_LE(spinner->getBottom(), line->getBottom()) << "on the line's own row";

    synth::test::flushMessageQueue();
    synth::AIProvider::AIResponse response;
    response.success = true;
    response.content = "Hi there.";
    provider->resolvePrompt(response);
    synth::test::waitUntil([&] { return !chat.isWaiting(); });
    EXPECT_EQ(chat.getWaitingSpinnerForTesting(), nullptr) << "the reply replaces the thinking row";
}

// The thinking line stays on screen and its time counts up while the provider stays silent (no reply, no timeout).
TEST(AIChatWaitingFadeTest, TheThinkingLineKeepsShowingAndItsTimerCountsUpWhileTheProviderIsSilent) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    FadeAnimateGuard guard;
    findInput(chat)->setText("hello");
    chat.triggerSend();
    auto* line = chat.getWaitingLabelForTesting();
    ASSERT_NE(line, nullptr);
    EXPECT_EQ(line->getComponentID(), "chatThinkingLabel");
    EXPECT_TRUE(chat.getWaitingStatusText().startsWith("AI is thinking... "));
    const auto first = chat.getWaitingStatusText();

    synth::test::waitUntil([&] { return chat.getWaitingStatusText() != first; });
    EXPECT_NE(chat.getWaitingStatusText(), first) << "the timer moved on while the provider said nothing";
    EXPECT_TRUE(chat.getWaitingStatusText().startsWith("AI is thinking... "));
    EXPECT_TRUE(chat.isWaiting());
    ASSERT_NE(chat.getWaitingSpinnerForTesting(), nullptr) << "dot and line stay until the reply";
    EXPECT_TRUE(chat.getWaitingLabelForTesting()->isVisible());
    EXPECT_TRUE(chat.getWaitingSpinnerForTesting()->isVisible());
}

// Regression test for FRO2195: the thinking line had no accessible name, so a screen reader and the test mode's control
// list never met it. Its title is the line itself, elapsed time included, and follows the time.
TEST(AIChatWaitingFadeTest, TheThinkingLineHasAnAccessibleNameThatFollowsItsTimer) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    FadeAnimateGuard guard;
    findInput(chat)->setText("hello");
    chat.triggerSend();
    auto* line = chat.getWaitingLabelForTesting();
    ASSERT_NE(line, nullptr);
    EXPECT_TRUE(line->getTitle().startsWith("AI is thinking... "));
    EXPECT_EQ(line->getTitle(), chat.getWaitingStatusText());
    const auto first = line->getTitle();

    synth::test::waitUntil([&] { return chat.getWaitingStatusText() != first; });
    EXPECT_EQ(line->getTitle(), chat.getWaitingStatusText()) << "the name moves on with the time";
    EXPECT_NE(line->getTitle(), first);
}

// Regression test for FRO2196: Cancel sat over a Send that was still drawn, so "Send" showed through the "Cancel"
// label.
TEST(AIChatWaitingFadeTest, SendIsOutOfTheWayWhileCancelTakesItsPlace) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    FadeAnimateGuard guard(synth::ui::AnimationMode::off);
    auto* send = findSend(chat);
    ASSERT_NE(send, nullptr);
    EXPECT_TRUE(send->isVisible());
    findInput(chat)->setText("hello");
    chat.triggerSend();
    EXPECT_FALSE(send->isVisible()) << "Cancel takes Send's place";
    chat.simulateCancelClick();
    EXPECT_TRUE(send->isVisible()) << "Send is back once the request is over";
}

// With animations Off the dot is held at full strength (it does not pulse), so the proof still shows it.
TEST(AIChatWaitingFadeTest, UnderAnimationsOffTheThinkingDotStaysSteadyAtFullStrength) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    configureProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    FadeAnimateGuard guard(synth::ui::AnimationMode::off);
    findInput(chat)->setText("hello");
    chat.triggerSend();
    auto* dot = chat.getWaitingSpinnerForTesting();
    ASSERT_NE(dot, nullptr);
    auto centreAlpha = [&] {
        const auto image = dot->createComponentSnapshot(dot->getLocalBounds());
        return image.getPixelAt(image.getWidth() / 2, image.getHeight() / 2).getAlpha();
    };
    const auto before = centreAlpha();
    synth::test::waitUntil([] { return false; }, 700); // outlasts a pulse half-cycle; nothing to poll for
    EXPECT_EQ(centreAlpha(), before);
    EXPECT_EQ(before, 255);
}

// ---------------------------------------------------------------------------------------------------------------
// The pane never shows a pending state as static text: every state that waits for something (a request in flight, a
// plan updating, the sounds being checked or installed, a sign-in) has a busy dot that is pulsing, and every tooltip in
// the pane is written in plain words (a capital first, no em dash, no double space). Bug kind static-state-no-progress
// and wording-informal; the guard is the AIPaneBusySweep suite below, one case per pending state.
// ---------------------------------------------------------------------------------------------------------------

using synth::SongPlanCard;
using synth::SongSession;
using synth::SpinnerDot;

namespace {

constexpr const char* kBusySweepPlan =
    R"({"plan":{"title":"Plain","bpm":96,"key":"C major","special":"",
    "sections":[{"name":"Head","bars":16,"energy":3,"chords":"C","description":"theme"}],
    "tracks":[{"name":"Lead","role":"lead","instrument":"Oscillator","sound":"x","sections":["Head"]}],"lanes":[]},
    "price":{"units":5,"estimatedUsd":0.02},"steps":[{"id":"sections","kind":"sections","label":"Laying out"}],"token":"tok"})";

SongSession busySweepSession(const char* planJson) {
    SongSession session;
    juce::String error;
    EXPECT_TRUE(synth::songsteps::parsePlanReply(planJson, session.reply, error)) << error;
    session.adoptPlan(session.reply, true);
    return session;
}

void expectPulsingInPane(const SpinnerDot& dot, const juce::String& state) {
    EXPECT_TRUE(dot.isVisible()) << state << ": the busy dot is showing";
    EXPECT_TRUE(dot.isPulsing()) << state << ": the busy dot is pulsing, not a still picture";
}

// Every tooltip under `root` and its children, as "owner: text".
void collectTooltipsInPane(juce::Component& root, std::vector<juce::String>& out) {
    for (auto* child : root.getChildren()) {
        if (auto* client = dynamic_cast<juce::TooltipClient*>(child)) {
            const auto tip = client->getTooltip();
            if (tip.isNotEmpty())
                out.push_back(tip);
        }
        collectTooltipsInPane(*child, out);
    }
}

} // namespace

// Regression test for the plan update showing static text: the card's status line has a pulsing dot while it updates
// and the dot is gone, and stops, when the plan is back.
TEST(AIPaneBusySweep, APlanThatIsUpdatingShowsAPulsingDotUntilItIsBack) {
    FadeAnimateGuard guard;
    auto session = busySweepSession(kBusySweepPlan);
    SongPlanCard card(session, {});
    card.setSize(300, card.getRequiredHeight(300));
    EXPECT_FALSE(card.noticeDotForTesting().isVisible()) << "nothing pending, nothing spinning";

    session.phase = SongSession::Phase::replanning;
    card.refresh();
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    expectPulsingInPane(card.noticeDotForTesting(), "plan updating");
    EXPECT_FLOAT_EQ(card.noticeDotForTesting().getAlpha(), 1.0f);

    session.phase = SongSession::Phase::ready;
    card.refresh();
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(card.noticeDotForTesting().isVisible());
    EXPECT_FALSE(card.noticeDotForTesting().isPulsing()) << "the pulse stops with the dot";
}

TEST(AIPaneBusySweep, ThePlanUpdatingDotHoldsSteadyUnderAnimationsOff) {
    FadeAnimateGuard guard(synth::ui::AnimationMode::off);
    auto session = busySweepSession(kBusySweepPlan);
    session.phase = SongSession::Phase::replanning;
    SongPlanCard card(session, {});
    card.setSize(300, card.getRequiredHeight(300));
    EXPECT_TRUE(card.noticeDotForTesting().isVisible());
    EXPECT_FLOAT_EQ(card.noticeDotForTesting().alphaForTesting(), 1.0f) << "steady, fully drawn";
}

namespace {

// A sign-in that stays pending: the device code is issued and the token poll answers "not yet" for good.
synth::AuthClient::HttpResult pendingSignInAnswerInPane(const juce::String& url) {
    synth::AuthClient::HttpResult result;
    result.httpStatus = 400;
    result.body = R"({"error":"authorization_pending"})";
    if (url.endsWith("/v1/auth/device/code")) {
        result.httpStatus = 200;
        result.body =
            R"({"device_code":"dc1","user_code":"ABCD-1234","verification_uri":"https://agentsynth.app/activate",
            "verification_uri_complete":"https://agentsynth.app/activate?user_code=ABCD-1234","expires_in":900,"interval":1})";
    }
    return result;
}

} // namespace

TEST(AIPaneBusySweep, ASignInInProgressShowsAPulsingDotBesideSigningIn) {
    FadeAnimateGuard guard;
    synth::AccountService service{"http://mock-host:8787",
                                  [](const juce::String&, const juce::String& url, const juce::StringPairArray&,
                                     const juce::String&, int,
                                     const std::atomic<bool>&) { return pendingSignInAnswerInPane(url); },
                                  std::make_unique<synth::InMemoryTokenStore>()};
    juce::Component parent;
    parent.setSize(300, 40);
    synth::UsageWidget widget;
    parent.addAndMakeVisible(widget);
    widget.setBounds(0, 0, 100, synth::UsageWidget::kHeight);
    widget.setSummary(synth::usageSummaryOf(service.getSnapshot()));
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    juce::Component* dot = nullptr;
    for (auto* child : widget.getChildren())
        if (child->getComponentID() == "accountSigningDot")
            dot = child;
    ASSERT_NE(dot, nullptr);
    EXPECT_FALSE(dot->isVisible()) << "signed out: nothing pending";

    service.beginSignIn();
    synth::test::waitUntil([&] { return service.getSnapshot().state == synth::AccountState::SigningIn; });
    widget.setSummary(synth::usageSummaryOf(service.getSnapshot()));
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(widget.getTitle(), "Signing in...");
    expectPulsingInPane(*dynamic_cast<SpinnerDot*>(dot), "signing in");

    service.cancelSignIn();
    synth::test::waitUntil([&] { return service.getSnapshot().state == synth::AccountState::SignedOut; });
    widget.setSummary(synth::usageSummaryOf(service.getSnapshot()));
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(dot->isVisible());
}

TEST(AIPaneBusySweep, ARequestInFlightShowsAPulsingDotBesideTheThinkingLine) {
    FadeAnimateGuard guard;
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<DeferredPromptProvider>());
    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);
    for (auto* child : chat.getChildren())
        if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
            editor->setText("hello");
    chat.triggerSend();
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    auto* dots = dynamic_cast<synth::ThinkingDots*>(chat.getWaitingSpinnerForTesting());
    ASSERT_NE(dots, nullptr);
    EXPECT_TRUE(dots->isVisible());
    EXPECT_TRUE(dots->isPulsing()) << "waiting for an answer: the LED dots are pulsing, not a still picture";
}

TEST(AIPaneBusySweep, EveryTooltipInThePaneIsInPlainWords) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    juce::ApplicationProperties props;
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 700);
    EXPECT_TRUE(chat.showSongCardForTesting(kBusySweepPlan, "plan", 0, 0, {}));
    std::vector<juce::String> tips;
    collectTooltipsInPane(chat, tips);
    ASSERT_GT(tips.size(), 8u) << "the pane's buttons and the plan card's controls were found";
    for (const auto& tip : tips) {
        EXPECT_TRUE(juce::CharacterFunctions::isUpperCase(tip[0])) << "starts with a capital: " << tip;
        EXPECT_FALSE(tip.containsChar(juce::juce_wchar(0x2014))) << "no em dash: " << tip;
        EXPECT_FALSE(tip.contains("  ")) << "no double space: " << tip;
        EXPECT_FALSE(tip.containsIgnoreCase("in-flight")) << "plain words: " << tip;
    }
}

namespace {

// A request that gets no answer (the wait runs out, the provider reports a timeout, or the answer is empty) leaves a
// "No answer, try again" notice, whichever provider was asked.
class SilentProvider : public DeferredPromptProvider {
public:
    explicit SilentProvider(bool hostedProvider)
        : hosted(hostedProvider) {}
    bool isHosted() const override { return hosted; }
    RequestId sendPrompt(const std::vector<synth::AIProvider::Message>& conversation, CompletionCallback callback,
                         const juce::var& schema = juce::var(),
                         std::function<void(const juce::String&)> onDelta = {}) override {
        ++sends;
        return DeferredPromptProvider::sendPrompt(conversation, std::move(callback), schema, std::move(onDelta));
    }
    bool hosted;
    int sends = 0;
};

struct NoAnswerRig {
    explicit NoAnswerRig(bool hosted) {
        auto owned = std::make_unique<SilentProvider>(hosted);
        provider = owned.get();
        service.setProvider(std::move(owned));
        juce::PropertiesFile::Options options;
        options.applicationName = "NoAnswerTest";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
        chat = std::make_unique<synth::AIChatComponent>(service, props);
        chat->setSize(400, 600);
    }

    void send(const juce::String& text) {
        for (auto* child : chat->getChildren())
            if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
                editor->setText(text);
        chat->triggerSend();
    }

    void waitForTheWaitToEnd() {
        synth::test::waitUntil([&] { return !chat->isWaiting(); });
        ASSERT_FALSE(chat->isWaiting());
    }

    synth::AIChatNotice* newestNotice() {
        const auto count = chat->getMessageCountForTesting();
        return count == 0 ? nullptr : chat->noticeViewForTesting(count - 1);
    }

    AudioEngine engine;
    synth::AIIntegrationService service{engine.getGraph()};
    juce::ApplicationProperties props;
    SilentProvider* provider = nullptr;
    std::unique_ptr<synth::AIChatComponent> chat;
};

void expectNoAnswerNotice(synth::AIChatNotice* view, const juce::String& reason) {
    ASSERT_NE(view, nullptr) << "no notice stands where the reply would be";
    const auto text = view->allTextForTesting();
    EXPECT_TRUE(text.contains("No answer, try again")) << text;
    EXPECT_TRUE(text.contains(reason)) << text;
    EXPECT_FALSE(text.contains("could not reach")) << text;
    EXPECT_FALSE(text.contains("Nothing was spent")) << text;
    EXPECT_EQ(view->primaryButtonForTesting().getButtonText(), "Try again");
    EXPECT_TRUE(view->primaryButtonForTesting().isEnabled());
}

} // namespace

TEST(AIChatNoAnswerTest, ALocalModelThatStaysSilentLeavesANoticeThatSendsAgain) {
    NoAnswerRig rig(false);
    rig.chat->setRequestTimeoutMs(700);
    rig.send("hello");
    rig.waitForTheWaitToEnd();
    auto* view = rig.newestNotice();
    expectNoAnswerNotice(view, "No answer after 0 s");
    ASSERT_NE(view, nullptr);
    EXPECT_EQ(rig.chat->getMessageCountForTesting(), 2u) << "the request and one notice";

    view->primaryButtonForTesting().triggerClick();
    synth::test::waitUntil([&] { return rig.provider->sends == 2; });
    EXPECT_EQ(rig.provider->sends, 2) << "Try again sends the kept request";
}

TEST(AIChatNoAnswerTest, TheHostedServiceThatStaysSilentSaysNoAnswerNotUnreachable) {
    NoAnswerRig rig(true);
    rig.chat->setRequestTimeoutMs(700);
    rig.send("hello");
    rig.waitForTheWaitToEnd();
    expectNoAnswerNotice(rig.newestNotice(), "No answer after 0 s");
}

// Replacing the provider mid request (Settings) makes the old one answer Cancelled: the wait must not end in silence.
TEST(AIChatNoAnswerTest, ARequestTheProviderDropsOnItsOwnIsNoAnswer) {
    NoAnswerRig rig(false);
    rig.send("hello");
    synth::AIProvider::AIResponse dropped;
    dropped.error = {synth::AIProvider::AIErrorKind::Cancelled, "Error: shutting down."};
    rig.provider->resolvePrompt(dropped);
    rig.waitForTheWaitToEnd();
    expectNoAnswerNotice(rig.newestNotice(), "The request was dropped");
}

TEST(AIChatNoAnswerTest, ACancelledRequestsLateAnswerDoesNotEndTheNextOne) {
    NoAnswerRig rig(false);
    rig.send("hello");
    rig.chat->simulateCancelClick(); // the provider answers Cancelled, delivered on a later message
    rig.send("hello again");
    synth::test::waitUntil([&] { return !rig.chat->isWaiting(); }, 300);
    EXPECT_TRUE(rig.chat->isWaiting()) << "the second request is still waiting";
    EXPECT_EQ(rig.newestNotice(), nullptr);
}

TEST(AIChatNoAnswerTest, AProviderTimeoutErrorOrAnEmptyAnswerIsNoAnswer) {
    synth::AIProvider::AIResponse timedOut;
    timedOut.error = {synth::AIProvider::AIErrorKind::Timeout, "Error: Request timed out."};
    synth::AIProvider::AIResponse empty;
    empty.success = true;
    empty.content = "  \n";

    for (const bool hosted : {false, true}) {
        for (const auto& [response, reason] : {std::pair{timedOut, juce::String("No answer in time")},
                                               std::pair{empty, juce::String("The answer came back empty")}}) {
            SCOPED_TRACE((hosted ? "hosted, " : "local, ") + reason.toStdString());
            NoAnswerRig rig(hosted);
            rig.send("hello");
            rig.provider->resolvePrompt(response);
            rig.waitForTheWaitToEnd();
            expectNoAnswerNotice(rig.newestNotice(), reason);
        }
    }
}

// Every way a request can fail, for both kinds of provider, puts a next step in the reply's place. A cancel is the
// user's own act and is left out, as is None (no failure).
TEST(AIChatNoAnswerTest, EveryErrorKindLeavesANextStepButton) {
    using Kind = synth::AIProvider::AIErrorKind;
    const Kind kinds[] = {Kind::Network,   Kind::Auth,           Kind::Quota,
                          Kind::RateLimit, Kind::Server,         Kind::Schema,
                          Kind::Timeout,   Kind::TrialExhausted, Kind::ServiceCapacityExceeded};
    for (const bool hosted : {false, true}) {
        for (const auto kind : kinds) {
            SCOPED_TRACE((hosted ? "hosted, kind " : "local, kind ") + std::to_string((int)kind));
            NoAnswerRig rig(hosted);
            rig.send("hello");
            synth::AIProvider::AIResponse response;
            response.error = {kind, "Error: the server said no"};
            rig.provider->resolvePrompt(response);
            rig.waitForTheWaitToEnd();
            auto* view = rig.newestNotice();
            ASSERT_NE(view, nullptr) << "no notice stands where the reply would be";
            EXPECT_TRUE(view->primaryButtonForTesting().getButtonText().isNotEmpty());
            EXPECT_TRUE(view->primaryButtonForTesting().isEnabled());
        }
    }
}
