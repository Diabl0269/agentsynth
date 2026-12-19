// An outside agent's request through the chat (docs/ai/chat-component.md#requests-from-an-agent): it goes out exactly
// as a typed message, is marked as the agent's in the chat, and runs to the end on its own -- an edit plan applied as
// one undo step, a song plan built -- while every refusal comes before anything is sent.

#include "../../../TestWait.h"
#include "AI/Mcp/McpAgentAsk.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "SongChatRig.h"

using namespace plan_rig;
using State = synth::mcp::AgentAskResult::State;

namespace {

synth::mcp::AgentAskResult resultOf(synth::AIChatComponent& chat, int job) {
    const auto result = chat.agentAskTarget().agentAskResult(job);
    EXPECT_TRUE(result.has_value()) << "job " << job;
    return result.value_or(synth::mcp::AgentAskResult{State::failed, "no such job"});
}

int ask(synth::AIChatComponent& chat, const juce::String& request, juce::String* refusal = nullptr) {
    juce::String reason;
    const int job = chat.agentAskTarget().startAgentAsk(request, reason);
    if (refusal != nullptr)
        *refusal = reason;
    return job;
}

// An account the test sets by hand: signed out, or signed in with a given use count (the test-mode gate is opened for
// this process for as long as the object lives).
struct ScriptedAccount {
    explicit ScriptedAccount(int used = -1, int limit = 30) {
        synth::AccountService::allowTestAccountForProcess(true);
        account = std::make_unique<synth::AccountService>(
            "http://mock-host:8787",
            [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&, int,
               const std::atomic<bool>&) {
                synth::AuthClient::HttpResult result;
                result.transportFailed = true;
                return result;
            },
            std::make_unique<synth::InMemoryTokenStore>());
        if (used >= 0) {
            synth::AccountSnapshot snapshot;
            snapshot.state = synth::AccountState::SignedIn;
            snapshot.plan = "free";
            snapshot.entitlementKnown = true;
            snapshot.monthlyRequestLimit = limit;
            snapshot.requestsUsed = used;
            EXPECT_TRUE(account->setSnapshotForTesting(snapshot));
        }
    }
    ~ScriptedAccount() { synth::AccountService::allowTestAccountForProcess(false); }
    std::unique_ptr<synth::AccountService> account;
};

juce::String descriptionOfUserBubble(synth::AIChatComponent& chat) {
    juce::String found;
    std::function<void(juce::Component&)> walk = [&](juce::Component& c) {
        for (auto* child : c.getChildren()) {
            if (child->getDescription().contains("From your agent"))
                found = child->getDescription();
            walk(*child);
        }
    };
    walk(chat);
    return found;
}

} // namespace

TEST_F(AIChatComponentTest, AnAgentsEditPlanIsAppliedAsOneUndoStepAndMarkedAsTheAgents) {
    PlanRig rig;
    rig.service.setUndoManager(&rig.host.undo);
    rig.provider->answer = kPlan;
    const int job = ask(*rig.chat, "a bass track with a wobbling filter");
    ASSERT_GT(job, 0);
    EXPECT_EQ(resultOf(*rig.chat, job).state, State::working);
    synth::test::waitUntil([&] { return resultOf(*rig.chat, job).state != State::working; });

    const auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::done);
    EXPECT_TRUE(result.text.startsWith("Applied to the project as one undo step: Merges a patch")) << result.text;
    EXPECT_FALSE(result.text.contains("left.")) << "no account, so no use count";
    EXPECT_TRUE(result.text.endsWithChar('.') && !result.text.contains("..")) << result.text;
    EXPECT_TRUE(hasTrackNamed(rig.doc, "Bass"));
    EXPECT_EQ(rig.provider->capabilityCalls, 1);
    EXPECT_EQ(rig.chat->getMessageTextForTesting(0), "a bass track with a wobbling filter");
    EXPECT_TRUE(descriptionOfUserBubble(*rig.chat).contains("From your agent.")) << "the bubble says who sent it";
    EXPECT_NE(findButtonTitled(rig, "Undo edit plan"), nullptr) << "the card reads Applied, with its Undo";

    ASSERT_TRUE(rig.host.undo.undo());
    EXPECT_FALSE(hasTrackNamed(rig.doc, "Bass")) << "one undo takes the whole plan back";
}

TEST_F(AIChatComponentTest, AnAgentsRequestGoesOutWordForWordAsATypedOne) {
    PlanRig typed(/*hosted=*/false);
    typed.send("add a bass track and automate its cutoff");
    PlanRig agent(/*hosted=*/false);
    ASSERT_GT(ask(*agent.chat, "add a bass track and automate its cutoff"), 0);
    synth::test::waitUntil([&] { return agent.provider->sendPromptCalls > 0; });
    ASSERT_FALSE(typed.provider->lastConversation.empty());
    ASSERT_EQ(agent.provider->lastConversation.size(), typed.provider->lastConversation.size());
    for (size_t i = 0; i < typed.provider->lastConversation.size(); ++i)
        EXPECT_EQ(agent.provider->lastConversation[i].content, typed.provider->lastConversation[i].content) << i;
    EXPECT_EQ(juce::JSON::toString(agent.provider->lastSchema), juce::JSON::toString(typed.provider->lastSchema));
    EXPECT_TRUE(descriptionOfUserBubble(*typed.chat).isEmpty()) << "a typed message carries no agent mark";
}

// The hosted request, the one that spends a use: the body the service gets is the typed one, byte for byte.
TEST_F(AIChatComponentTest, AnAgentsHostedRequestBodyIsTheTypedOne) {
    PlanRig typed;
    typed.send("add a reverb to the lead");
    PlanRig agent;
    ASSERT_GT(ask(*agent.chat, "add a reverb to the lead"), 0);
    synth::test::waitUntil([&] { return agent.provider->capabilityCalls > 0; });
    ASSERT_EQ(typed.provider->capabilityCalls, 1);
    ASSERT_EQ(agent.provider->capabilityCalls, 1);
    EXPECT_EQ(agent.provider->lastCapability, typed.provider->lastCapability);
    EXPECT_TRUE(typed.provider->lastCapabilityBody.contains("add a reverb to the lead"));
    EXPECT_EQ(agent.provider->lastCapabilityBody, typed.provider->lastCapabilityBody);
}

TEST_F(AIChatComponentTest, AnAgentsQuestionEndsDoneWithTheAnswer) {
    PlanRig rig(/*hosted=*/false);
    rig.provider->answer = "A low-pass filter keeps the lows.";
    const int job = ask(*rig.chat, "hello, how are you today?");
    synth::test::waitUntil([&] { return resultOf(*rig.chat, job).state != State::working; });
    const auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::done);
    EXPECT_EQ(result.text, "A low-pass filter keeps the lows.");
}

TEST_F(AIChatComponentTest, ASignedOutAgentAskIsRefusedBeforeAnythingIsSent) {
    PlanRig rig;
    ScriptedAccount signedOut;
    rig.chat->setAccountService(signedOut.account.get());
    juce::String refusal;
    EXPECT_EQ(ask(*rig.chat, "add a reverb", &refusal), 0);
    EXPECT_EQ(refusal, "Sign in to Agent Synth first: open the AI panel and press Sign in.");
    EXPECT_EQ(rig.provider->capabilityCalls + rig.provider->sendPromptCalls, 0);
    EXPECT_EQ(rig.chat->getMessageCountForTesting(), 0u);
    rig.chat->setAccountService(nullptr);
}

TEST_F(AIChatComponentTest, AnAgentAskWithNoUsesLeftIsRefusedBeforeAnythingIsSent) {
    PlanRig rig;
    ScriptedAccount spent(30, 30);
    rig.chat->setAccountService(spent.account.get());
    juce::String refusal;
    EXPECT_EQ(ask(*rig.chat, "add a reverb", &refusal), 0);
    EXPECT_EQ(refusal, "No AI uses left this month (30 of 30 used). Nothing was sent.");
    EXPECT_EQ(rig.provider->capabilityCalls + rig.provider->sendPromptCalls, 0);
    rig.chat->setAccountService(nullptr);
}

TEST_F(AIChatComponentTest, AnAgentAskWhileTheChatIsBusyOrEmptyIsRefused) {
    PlanRig rig;
    juce::String refusal;
    EXPECT_EQ(ask(*rig.chat, "   ", &refusal), 0);
    EXPECT_TRUE(refusal.startsWith("The request is empty")) << refusal;
    const int first = ask(*rig.chat, "add a reverb");
    ASSERT_GT(first, 0);
    EXPECT_EQ(ask(*rig.chat, "add a delay", &refusal), 0) << "the first request is still out";
    EXPECT_TRUE(refusal.startsWith("The AI chat is busy")) << refusal;
    synth::test::waitUntil([&] { return resultOf(*rig.chat, first).state != State::working; });
    EXPECT_EQ(rig.provider->capabilityCalls, 1);
    rig.chat->setProjectLoading(true);
    EXPECT_EQ(ask(*rig.chat, "add a delay", &refusal), 0);
    EXPECT_TRUE(refusal.startsWith("A project is opening")) << refusal;
}

TEST_F(AIChatComponentTest, CancelInTheChatEndsTheAgentsJobAndNothingIsApplied) {
    PlanRig rig;
    rig.provider->answer = kPlan;
    const int job = ask(*rig.chat, "a bass track with a wobbling filter");
    rig.chat->simulateCancelClick();
    const auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::failed);
    EXPECT_EQ(result.text, "Cancelled in the AI chat.");
    EXPECT_FALSE(hasTrackNamed(rig.doc, "Bass"));
}

TEST_F(AIChatComponentTest, ANewChatEndsTheAgentsJobAndItsLateAnswerIsNotApplied) {
    PlanRig rig;
    rig.provider->answer = kPlan;
    const int job = ask(*rig.chat, "a bass track with a wobbling filter");
    rig.chat->simulateNewChatForTesting();
    synth::test::waitUntil([&] { return rig.chat->getMessageCountForTesting() > 0; }); // the late answer lands
    const auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::failed);
    EXPECT_EQ(result.text, "The chat was cleared or another project opened.");
    EXPECT_FALSE(hasTrackNamed(rig.doc, "Bass"));
}

TEST_F(AIChatComponentTest, OpeningOrReplacingTheProjectEndsTheAgentsJobAndItsAnswerIsNotApplied) {
    for (const bool throughTheLoad : {true, false}) {
        PlanRig rig;
        rig.provider->answer = kPlan;
        const int job = ask(*rig.chat, "a bass track with a wobbling filter");
        if (throughTheLoad)
            rig.chat->setProjectLoading(true); // Open: the project load pipeline
        else
            rig.chat->documentReplacing(); // New or a preset: the unsaved-changes gate
        synth::test::waitUntil([&] { return rig.chat->getMessageCountForTesting() > 1; }); // the late answer lands
        const auto result = resultOf(*rig.chat, job);
        EXPECT_EQ(result.state, State::failed) << throughTheLoad;
        EXPECT_EQ(result.text, "The chat was cleared or another project opened.");
        EXPECT_FALSE(hasTrackNamed(rig.doc, "Bass")) << throughTheLoad;
    }
}

TEST_F(AIChatComponentTest, AProviderErrorFailsTheAgentsJobWithItsMessage) {
    song_chat_rig::SongRig rig;
    rig.provider->failure.kind = synth::AIProvider::AIErrorKind::Network;
    rig.provider->failure.message = "Error: could not reach the server";
    const int job = ask(*rig.chat, "add a reverb to the lead");
    synth::test::waitUntil([&] { return resultOf(*rig.chat, job).state != State::working; });
    const auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::failed);
    EXPECT_EQ(result.text, "could not reach the server");
}

// The first plan names a module the project does not have; the chat asks once more by itself, and the job waits for
// that second answer instead of failing on the first.
TEST_F(AIChatComponentTest, ARefusedPlanThatIsRetriedKeepsTheJobWorkingUntilTheRetryApplies) {
    song_chat_rig::SongRig rig;
    rig.provider->holdCapability = true;
    const int job = ask(*rig.chat, "add a reverb to the lead");
    synth::test::waitUntil([&] { return rig.provider->heldCapability != nullptr; });
    ASSERT_NE(rig.provider->heldCapability, nullptr);

    auto answer = [&](const juce::String& content) {
        synth::AIProvider::AIResponse response;
        response.success = true;
        response.content = content;
        auto callback = std::move(rig.provider->heldCapability);
        rig.provider->heldCapability = nullptr;
        callback(response);
    };
    answer(R"({"mode":"merge","nodes":[{"id":1,"type":"Oscillator"}],)"
           R"("connections":[{"src":1,"srcPort":0,"dst":99,"dstPort":0}]})");
    synth::test::waitUntil([&] { return rig.provider->heldCapability != nullptr; });
    ASSERT_NE(rig.provider->heldCapability, nullptr) << "the refused plan is asked for again";
    auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::working);
    EXPECT_EQ(result.text, "the first answer did not fit the project, asking again");

    answer(rig.provider->capabilityContent);
    synth::test::waitUntil([&] { return resultOf(*rig.chat, job).state != State::working; });
    result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::done) << result.text;
    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), 2);
}

TEST_F(AIChatComponentTest, AnAgentsSongIsPlannedThenBuiltWithoutAPress) {
    song_chat_rig::SongRig rig;
    const int job = ask(*rig.chat, "make me a dark drum and bass song");
    synth::test::waitUntil(
        [&] { return !rig.provider->routes.empty() && rig.provider->routes.back() == "/v1/song/build"; });
    ASSERT_EQ(rig.provider->routes.back(), juce::String("/v1/song/build")) << "Build was pressed for the agent";
    EXPECT_EQ(resultOf(*rig.chat, job).text, "building the song");

    rig.provider->line(R"({"type":"steps","steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"},)"
                       R"({"id":"sections","kind":"sections","label":"Laying out"}]})");
    rig.provider->line(R"({"type":"step","id":"track:Kit","status":"running"})");
    synth::test::waitUntil([&] { return resultOf(*rig.chat, job).text.contains("step 1 of 2"); });
    EXPECT_EQ(resultOf(*rig.chat, job).text, "building the song, step 1 of 2");

    rig.provider->line(R"({"type":"step","id":"track:Kit","status":"done","ms":900})");
    rig.provider->line(R"({"type":"step","id":"sections","status":"done"})");
    rig.provider->line(juce::String(R"({"type":"done","envelope":)") + song_chat_rig::kEnvelope +
                       R"(,"notes":[],"summary":{"tracks":1,"sections":2,"bars":48,"seconds":66}})");
    rig.provider->end();
    synth::test::waitUntil([&] { return resultOf(*rig.chat, job).state != State::working; });
    const auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::done);
    EXPECT_EQ(result.text, "Built the song \"Dark drum and bass\" into the project as one undo step (1 track).");
    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), 2);
}

TEST_F(AIChatComponentTest, AnAgentsSongThatNeedsMoreUsesThanAreLeftIsNotBuilt) {
    song_chat_rig::SongRig rig;
    ScriptedAccount almostSpent(28, 30); // 2 left; the plan costs 5
    rig.chat->setAccountService(almostSpent.account.get());
    const int job = ask(*rig.chat, "make me a dark drum and bass song");
    synth::test::waitUntil([&] { return resultOf(*rig.chat, job).state != State::working; });
    const auto result = resultOf(*rig.chat, job);
    EXPECT_EQ(result.state, State::failed);
    EXPECT_EQ(result.text, "The song needs 5 uses and you have 2 left; nothing was built. The plan is in the AI chat.");
    for (const auto& route : rig.provider->routes)
        EXPECT_NE(route, juce::String("/v1/song/build"));
    EXPECT_NE(rig.planCard(), nullptr) << "the plan waits in the chat";
    rig.chat->setAccountService(nullptr);
}
