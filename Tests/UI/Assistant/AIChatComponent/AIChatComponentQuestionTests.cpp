// A question in the chat: told apart from a request, never sent as a song, answered as plain text with no card, held
// with a neutral sign-in notice while signed out, and asked of a local model with the project but no schema.
#include "../../Settings/AccountTestFixture.h"
#include "Modules/FilterModule.h"
#include "PlanRig.h"
#include "SongChatRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"
#include "UI/Assistant/AIChatComponent/ChatQuestion.h"

using plan_rig::PlanRig;
using song_chat_rig::SongRig;
using synth::AIChatComponent;

namespace {
constexpr const char* kNoEdits = R"("nodes":[],"connections":[],"remove":[],"timelineOps":[])";
const juce::String kAnswerOnly =
    juce::String(R"({"answer":"The lead runs through a Reverb and a Delay.","mode":"merge",)") + kNoEdits + "}";
const juce::String kBarePlan = juce::String(R"({"mode":"merge",)") + kNoEdits + "}";
const juce::String kNothingLine = "There is nothing to change in the project for this.";

juce::String lastText(AIChatComponent& chat) {
    return chat.getMessageTextForTesting(chat.getMessageCountForTesting() - 1);
}
bool lastHasCard(AIChatComponent& chat) { return chat.hasEditPlanCardForTesting(chat.getMessageCountForTesting() - 1); }
int userBubbles(AIChatComponent& chat, const juce::String& text) {
    int count = 0;
    for (size_t i = 0; i < chat.getMessageCountForTesting(); ++i)
        count += chat.getMessageTextForTesting(i) == text ? 1 : 0;
    return count;
}
} // namespace

TEST(ChatQuestion, QuestionsAreToldFromRequests) {
    using synth::chatquestion::isQuestion;
    for (const char* text : {"tell me about the fx in our song",
                             "tell me about my effects",
                             "what key is this song in?",
                             "why does the drop sound thin?",
                             "why can't I hear the chorus?",
                             "why won't the delay sync?",
                             "why don't I hear the reverb?",
                             "why do we hear clicks",
                             "how does the sidechain work here",
                             "explain what this patch does",
                             "Explain what this patch does",
                             "what does the filter cutoff do",
                             "What's the BPM?",
                             "how do I add a filter?",
                             "what should I add to the lead?",
                             "how can I make the drums punchier?",
                             "is there a drop in this song?",
                             "does this song use a sidechain",
                             "should I add a compressor?",
                             "can you explain the routing?",
                             "hey synthy, please tell me what the LFO is doing",
                             "what's the difference between solo and mute?",
                             "why is the kick quiet and where is the bass?",
                             "which tracks have reverb",
                             "describe the lead",
                             "what can you do?",
                             "how many bars is the intro",
                             "when does the bass come in"})
        EXPECT_TRUE(isQuestion(text)) << text;
    EXPECT_TRUE(isQuestion(juce::String::fromUTF8("what\xE2\x80\x99s in this patch")));
    for (const auto dash : {juce::juce_wchar(0x2013), juce::juce_wchar(0x2015)}) // a long dash parts two clauses
        EXPECT_FALSE(isQuestion("why is it dry" + juce::String::charToString(dash) + "sidechain it to the kick"));
    for (const char* text : {"",
                             "hello",
                             "can you add reverb?",
                             "could you make a song about rain?",
                             "how about a slower LFO?",
                             "why don't you write me a lofi tune?",
                             "why don't you add reverb",
                             "why can't we have a longer intro",
                             "why is it muddy? fix it",
                             "why is it muddy, fix it",
                             "why is it muddy - fix it",
                             "why is it muddy can you fix it",
                             "what about a darker bass",
                             "explain what this patch does and make it brighter",
                             "what key is this in? change it to D minor",
                             "what if the bass was darker",
                             "why not add a pad",
                             "is it possible to add reverb?",
                             "are you able to make it louder?",
                             "when the drop hits, add a crash",
                             "where the chorus starts put a riser",
                             "have the drums drop out",
                             "do a drum fill",
                             "what the song needs is a bassline",
                             "what a tune, make another",
                             "what i want is a dark techno song",
                             "how does it sound? let's add a pad",
                             "make the bass darker",
                             "add reverb",
                             "the bass is too loud?",
                             "tell me a song",
                             "why is it dry? sidechain it to the kick",
                             "do you think you could make it warmer?"})
        EXPECT_FALSE(isQuestion(text)) << text;
}

// Regression test for FRO3098: a question naming the song came back as a song plan to build.
TEST_F(AIChatComponentTest, AHostedQuestionIsAnsweredInTextWithNoCard) {
    SongRig rig;
    rig.provider->capabilityContent = kAnswerOnly;
    rig.send("tell me about the fx in our song");
    EXPECT_TRUE(rig.provider->routes.empty()) << "no song plan for a question";
    ASSERT_EQ(rig.provider->capabilityCalls.size(), 1u);
    EXPECT_EQ(lastText(*rig.chat), juce::String("The lead runs through a Reverb and a Delay."));
    EXPECT_FALSE(lastHasCard(*rig.chat));
    EXPECT_TRUE(rig.chat->getLastPlanJsonForTesting().isEmpty());

    const auto turn = rig.chat->buildChatExportForTesting()["turns"][0];
    EXPECT_EQ(turn["kind"].toString(), juce::String("chat"));
    EXPECT_TRUE(juce::JSON::toString(turn).contains("The lead runs through a Reverb and a Delay."));
    EXPECT_FALSE(juce::JSON::toString(turn).contains("timelineOps\\\"")) << "the words, not the raw envelope";
}

TEST_F(AIChatComponentTest, APlanThatChangesNothingIsAShortHonestLineAndKeepsItsSuggestions) {
    SongRig rig;
    rig.provider->capabilityContent = kBarePlan;
    rig.send("explain what this patch does");
    EXPECT_EQ(lastText(*rig.chat), kNothingLine);
    EXPECT_FALSE(lastHasCard(*rig.chat));
    EXPECT_EQ(rig.provider->capabilityCalls.size(), 1u) << "an answer, not a refused plan: nothing asks again";

    rig.provider->capabilityContent = R"({"answer":"It is a saw lead.","suggestions":["Brighten the lead"]})";
    rig.send("what is it?");
    EXPECT_EQ(lastText(*rig.chat), juce::String("It is a saw lead.")) << "an answer with no plan keys at all";
    EXPECT_FALSE(lastHasCard(*rig.chat));
}

TEST_F(AIChatComponentTest, AnAnswerBesideARealPlanIsTheTextAboveItsCard) {
    PlanRig rig;
    auto plan = juce::JSON::parse(plan_rig::kPatchOnly);
    plan.getDynamicObject()->setProperty("answer", "I added an oscillator.");
    rig.provider->answer = juce::JSON::toString(plan);
    rig.send("add an oscillator");
    EXPECT_EQ(lastText(*rig.chat), juce::String("I added an oscillator."));
    EXPECT_NE(rig.applyButton(), nullptr);
    EXPECT_FALSE(rig.chat->getLastPlanJsonForTesting().contains("answer")) << "never applied or saved with the plan";
}

// What the preview shows decides, not how empty the lists are.
TEST_F(AIChatComponentTest, AnEmptyReplaceAndAPatternChangeAreEditsAndARepeatedValueIsNot) {
    PlanRig rig;
    rig.provider->answer = R"({"mode":"merge","nodes":[{"id":7100,"type":"Sequencer"}],"connections":[]})";
    rig.send("add a sequencer");
    ASSERT_NE(rig.applyButton(), nullptr);
    rig.applyButton()->onClick();
    ASSERT_TRUE(
        synth::test::waitUntil([&] { return plan_rig::countNodesOfType(rig.engine.getGraph(), "Sequencer") == 1; }));
    int id = 0;
    for (auto* node : rig.engine.getGraph().getNodes())
        id = (int)node->nodeID.uid;

    rig.provider->answer = R"({"mode":"replace","nodes":[],"connections":[],"answer":"Cleared."})";
    rig.send("clear the patch");
    EXPECT_TRUE(lastHasCard(*rig.chat)) << "an empty replace empties the project: it needs its Apply";

    const auto pattern = [id](int pitch) {
        return R"({"mode":"merge","connections":[],"nodes":[{"id":)" + juce::String(id) +
               R"(,"type":"Sequencer","state":{"steps":[{"pitch":)" + juce::String(pitch) +
               R"(,"velocity":100},{"pitch":43,"velocity":90}]}}]})";
    };
    rig.provider->answer = pattern(36);
    rig.send("change the pattern");
    EXPECT_TRUE(lastHasCard(*rig.chat)) << "a pattern is an edit the change list does not name";

    rig.provider->answer = R"({"mode":"merge","connections":[],"nodes":[{"id":)" + juce::String(id) +
                           R"(,"type":"Sequencer"}],"answer":"It already does that."})";
    rig.send("change the sequencer to what it is");
    EXPECT_FALSE(lastHasCard(*rig.chat));
    EXPECT_EQ(lastText(*rig.chat), juce::String("It already does that."));
}

TEST_F(AIChatComponentTest, AReopenedChatKeepsTheTextTurnsAndTheCardsApart) {
    PlanRig rig;
    rig.provider->answer = plan_rig::kPatchOnly;
    rig.send("add an oscillator");
    ASSERT_NE(rig.applyButton(), nullptr);
    rig.applyButton()->onClick();
    juce::MessageManager::getInstance()->runDispatchLoopUntil(50);

    // As the server keeps a chat: the raw envelopes, with no word on what was applied since.
    int osc = 0;
    for (auto* node : rig.engine.getGraph().getNodes())
        if (node->getProcessor()->getName().contains("Osc"))
            osc = (int)node->nodeID.uid;
    const auto applied = R"({"mode":"merge","connections":[],"nodes":[{"id":)" + juce::String(osc) +
                         R"(,"type":"Oscillator"}],"answer":"Done."})";
    rig.service.setHistory({{"user", "tell me about my effects"},
                            {"assistant", kAnswerOnly},
                            {"user", "add an oscillator"},
                            {"assistant", applied},
                            {"user", "explain it"},
                            {"assistant", "Here is what I would change.\n```json\n" + kBarePlan + "\n```"}});
    AIChatComponent reopened(rig.service, rig.props);
    ASSERT_EQ(reopened.getMessageCountForTesting(), 6u);
    EXPECT_EQ(reopened.getMessageTextForTesting(1), juce::String("The lead runs through a Reverb and a Delay."));
    EXPECT_FALSE(reopened.hasEditPlanCardForTesting(1));
    EXPECT_EQ(reopened.getMessageTextForTesting(3), juce::String("Done."));
    EXPECT_TRUE(reopened.hasEditPlanCardForTesting(3)) << "already in the project: its preview finds nothing to do now";
    EXPECT_EQ(reopened.getMessageTextForTesting(5), kNothingLine) << "an old saved empty plan";
    EXPECT_FALSE(reopened.hasEditPlanCardForTesting(5));
}

TEST_F(AIChatComponentTest, AQuestionBesideAWaitingSongPlanLeavesThePlanAndTellsTheModelAboutIt) {
    SongRig rig;
    rig.send("dark drum and bass");
    ASSERT_NE(rig.planCard(), nullptr);
    rig.provider->capabilityContent = kAnswerOnly;
    rig.send("why is the drop so long?");
    EXPECT_EQ(rig.provider->routes.size(), 1u) << "no new plan for a question";
    ASSERT_EQ(rig.provider->capabilityPrompts.size(), 1);
    const auto prompt = rig.provider->capabilityPrompts[0];
    EXPECT_TRUE(prompt.startsWith("[Song plan waiting to be built: Dark drum and bass]")) << prompt;
    EXPECT_TRUE(prompt.contains("Drop, 32 bars, Am, full")) << prompt;
    EXPECT_TRUE(prompt.endsWith("[End reply context]\nwhy is the drop so long?")) << prompt;
    EXPECT_FALSE(prompt.contains("Build on that change"));
    EXPECT_TRUE(rig.chat->cardReplyForTesting().replyTitleAt(2).isEmpty()) << "the user replied on no card";
    EXPECT_EQ(rig.chat->getLastSongSessionForTesting()->phase, synth::SongSession::Phase::ready);
    ASSERT_NE(rig.chat->getSongCardForTesting(1), nullptr) << "the plan card is still there";

    rig.send("make the bass darker");
    ASSERT_EQ(rig.provider->routes.size(), 2u) << "a change still goes to the waiting plan";
    EXPECT_TRUE(rig.provider->planBodies[1]["previousPlan"].isObject());

    // Reopened, the question reads as it was typed.
    const auto parsed = synth::cardreply::parse(prompt);
    ASSERT_TRUE(parsed.has_value());
    EXPECT_EQ(parsed->userText, juce::String("why is the drop so long?"));
    EXPECT_TRUE(parsed->title.isEmpty());
}

// Regression test for FRO3098: signed out, a question was met with "Sign in to create" and a price.
TEST_F(AIChatComponentTest, ASignedOutQuestionOnlyAsksToSignInAndGoesOutOnceSignedIn) {
    account_test::FakeAccountServer server;
    synth::AccountService account("http://mock-host:8787", server.performer(),
                                  std::make_unique<synth::InMemoryTokenStore>());
    SongRig rig;
    int sent = 0;
    rig.chat->onMessageSent = [&] { ++sent; };
    rig.chat->setAccountService(&account);
    rig.provider->capabilityContent = kAnswerOnly;
    for (const char* text : {"what key is this song in?", "tell me about my effects"}) {
        rig.send(text);
        EXPECT_TRUE(rig.provider->routes.empty() && rig.provider->capabilityCalls.empty()) << text;
        auto* notice = rig.chat->noticeViewForTesting(rig.chat->getMessageCountForTesting() - 1);
        ASSERT_NE(notice, nullptr) << text;
        const auto words = notice->getTitle() + " " + notice->getDescription();
        EXPECT_EQ(notice->getTitle(), juce::String("Sign in to continue"));
        for (const char* never : {"create", "Uses", "uses", "spent", "again"})
            EXPECT_FALSE(words.contains(never)) << never << " in: " << words;
    }
    EXPECT_EQ(sent, 0) << "nothing went out";

    auto store = std::make_unique<synth::InMemoryTokenStore>();
    store->save("stored-refresh-token");
    synth::AccountService signedIn("http://mock-host:8787", server.performer(), std::move(store));
    rig.chat->setAccountService(&signedIn);
    signedIn.attemptSilentSignIn();
    EXPECT_TRUE(
        synth::test::waitUntil([&] { return lastText(*rig.chat) == "The lead runs through a Reverb and a Delay."; }));
    EXPECT_EQ(rig.provider->capabilityCalls.size(), 1u);
    EXPECT_EQ(userBubbles(*rig.chat, "tell me about my effects"), 1);
    EXPECT_EQ(lastText(*rig.chat), juce::String("The lead runs through a Reverb and a Delay."));
    rig.chat->setAccountService(nullptr);
}

TEST_F(AIChatComponentTest, ALocalQuestionCarriesTheProjectButNoSchema) {
    for (const bool withTimeline : {true, false}) {
        PlanRig rig(/*hosted=*/false, withTimeline);
        rig.engine.getGraph().addNode(std::make_unique<FilterModule>());
        rig.provider->answer = "It is a low-pass filter.";
        for (const char* text : {"what does the filter cutoff do", "why is it so quiet?"}) {
            rig.send(text);
            EXPECT_TRUE(rig.provider->lastSchema.isVoid()) << text;
            ASSERT_FALSE(rig.provider->lastConversation.empty());
            const auto content = rig.provider->lastConversation.back().content;
            EXPECT_TRUE(content.contains("Current patch state:") && content.contains("\"Filter\"")) << content;
            EXPECT_TRUE(content.endsWith(juce::String("User question: ") + text)) << content;
            EXPECT_FALSE(content.contains("writeLane")) << "no edit instructions";
            EXPECT_EQ(lastText(*rig.chat), juce::String("It is a low-pass filter."));
        }
        rig.provider->answer = plan_rig::kPatchOnly;
        rig.send("add a filter");
        EXPECT_FALSE(rig.provider->lastSchema.isVoid()) << "an edit keeps its schema";
    }
}
