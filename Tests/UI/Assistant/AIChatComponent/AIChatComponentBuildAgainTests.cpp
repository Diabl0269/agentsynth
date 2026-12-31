// AIChatComponentBuildAgainTests.cpp
// A song build that ended without a song (failed, cancelled or refused) offers Build again on its card: what it
// sends and charges, a second press, an expired plan, a refused song that can be applied again for free, and the
// text a cancelled request leaves in the box.

#include "../../../TestWait.h"
#include "AIChatComponentTestFixture.h"
#include "SongChatRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"

#include <algorithm>

namespace {

using namespace song_chat_rig;
using Phase = synth::SongSession::Phase;

constexpr const char* kTrackEnvelope = R"({"mode":"merge","nodes":[],"connections":[],)"
                                       R"("timelineOps":[{"op":"addInstrumentTrack","name":"Bass",)"
                                       R"("instrument":"Oscillator"}]})";

// A press posts its click, then the handler, then the provider's answer: drain the queue once for each link.
void settle() {
    for (int turn = 0; turn < 5; ++turn)
        synth::test::flushMessageQueue();
}

struct BuildRig : SongRig {
    int buildsSent() const {
        return (int)std::count(provider->routes.begin(), provider->routes.end(), juce::String("/v1/song/build"));
    }
    std::shared_ptr<synth::SongSession> session() { return chat->getLastSongSessionForTesting(); }
    void planAndBuild() {
        send("dark drum and bass");
        planCard()->pressBuildForTesting();
        ASSERT_TRUE(synth::test::waitUntil([this] { return buildCard() != nullptr; }));
    }
    void failBuild() {
        planAndBuild();
        provider->line(R"({"type":"error","message":"The build failed","refunded":true})");
        provider->end();
        settle();
    }
    void finish(const juce::String& envelope) {
        provider->line(R"({"type":"done","envelope":)" + envelope +
                       R"(,"notes":[],"summary":{"tracks":1,"sections":2,"bars":48,"seconds":66}})");
        provider->end();
        settle();
    }
    void pressBuildAgain() {
        ASSERT_NE(buildCard(), nullptr);
        ASSERT_TRUE(buildCard()->buildAgainShownForTesting());
        buildCard()->buildAgainButtonForTesting().triggerClick();
        settle();
    }
};

// As a hand does it: the typed text has arrived before Send is pressed. (setText reports its change later, and that
// late report would put the text back into a box cleared in the same turn.)
void typeAndSend(SongRig& rig, const juce::String& text) {
    rig.chat->getInputFieldForTesting().setText(text);
    settle();
    rig.chat->triggerSend();
    settle();
}

const juce::String kBuildAgain = juce::String::fromUTF8("Build again \xC2\xB7 5 uses");

} // namespace

TEST_F(AIChatComponentTest, AFailedBuildOffersBuildAgainWithItsPrice) {
    BuildRig rig;
    rig.failBuild();
    ASSERT_NE(rig.buildCard(), nullptr);
    ASSERT_TRUE(rig.buildCard()->buildAgainShownForTesting());
    auto& button = rig.buildCard()->buildAgainButtonForTesting();
    EXPECT_EQ(button.getButtonText(), kBuildAgain);
    EXPECT_EQ(button.getTitle(), juce::String("Build again, 5 uses"));
    EXPECT_EQ(button.getTooltip(), juce::String("Spend 5 uses to build this song again"));
    EXPECT_TRUE(button.getWantsKeyboardFocus());
}

TEST_F(AIChatComponentTest, ARunningOrBuiltCardHasNoBuildAgain) {
    BuildRig rig;
    rig.planAndBuild();
    EXPECT_FALSE(rig.buildCard()->buildAgainShownForTesting());
    rig.finish(kEnvelope);
    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_FALSE(rig.buildCard()->buildAgainShownForTesting());
}

TEST_F(AIChatComponentTest, EnterOnBuildAgainBuildsTheSamePlanOnceWithoutASecondBubble) {
    BuildRig rig;
    rig.failBuild();
    const auto messages = rig.chat->getMessageCountForTesting();
    const auto plans = rig.provider->planBodies.size();
    ASSERT_TRUE(static_cast<juce::Component&>(rig.buildCard()->buildAgainButtonForTesting())
                    .keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    settle();
    EXPECT_EQ(rig.buildsSent(), 2);
    EXPECT_EQ(rig.provider->buildBody["token"].toString(), juce::String("tok"));
    EXPECT_EQ(rig.provider->planBodies.size(), plans);
    EXPECT_EQ(rig.chat->getMessageCountForTesting(), messages);
    EXPECT_EQ(rig.session()->phase, Phase::building);
    EXPECT_FALSE(rig.buildCard()->buildAgainShownForTesting());
}

TEST_F(AIChatComponentTest, PressingBuildAgainTwiceSendsOneBuild) {
    BuildRig rig;
    rig.failBuild();
    auto& button = rig.buildCard()->buildAgainButtonForTesting();
    button.triggerClick();
    button.triggerClick();
    settle();
    EXPECT_EQ(rig.buildsSent(), 2);
}

TEST_F(AIChatComponentTest, ACancelledBuildOffersBuildAgainAndTheRebuildCanSucceed) {
    BuildRig rig;
    rig.planAndBuild();
    rig.chat->simulateCancelClick();
    settle();
    rig.pressBuildAgain();
    ASSERT_EQ(rig.buildsSent(), 2);
    rig.finish(kEnvelope);
    EXPECT_EQ(rig.session()->phase, Phase::built);
    EXPECT_EQ(rig.engine.getGraph().getNumNodes(), 2);
}

// The song-build half of the failed-request guard: however the build's stream ends without a song, the card that is
// left has a next step. A used-up month goes back to the plan card under the limit notice; the rest offer Build again.
TEST_F(AIChatComponentTest, EveryBuildErrorKindLeavesANextStepOnTheCard) {
    using Kind = synth::AIProvider::AIErrorKind;
    const Kind kinds[] = {Kind::Network,   Kind::Auth,          Kind::Quota,   Kind::RateLimit,
                          Kind::Server,    Kind::Schema,        Kind::Timeout, Kind::ServiceCapacityExceeded,
                          Kind::Cancelled, Kind::TrialExhausted};
    for (const auto kind : kinds) {
        SCOPED_TRACE("kind " + std::to_string((int)kind));
        BuildRig rig;
        rig.planAndBuild();
        synth::AIProvider::AIResponse response;
        response.error = {kind, "Error: the server said no"};
        auto finished = std::move(rig.provider->onFinished);
        rig.provider->onFinished = nullptr;
        finished(response);
        settle();
        if (kind == Kind::Quota) {
            EXPECT_EQ(rig.session()->phase, Phase::ready);
            auto* notice = rig.chat->noticeViewForTesting(rig.chat->getMessageCountForTesting() - 1);
            ASSERT_NE(notice, nullptr);
            EXPECT_TRUE(notice->primaryButtonForTesting().getButtonText().isNotEmpty());
            continue;
        }
        ASSERT_NE(rig.buildCard(), nullptr);
        EXPECT_TRUE(rig.buildCard()->buildAgainShownForTesting());
        EXPECT_TRUE(rig.buildCard()->buildAgainButtonForTesting().isEnabled());
    }
}

// The cancelled stream can report back after the next build has started.
TEST_F(AIChatComponentTest, ALateAnswerFromTheCancelledStreamLeavesTheNewBuildAlone) {
    BuildRig rig;
    rig.provider->holdCancelAnswer = true;
    rig.planAndBuild();
    rig.provider->line(stepsLine("b1")); // a build that has named itself is closed by the Cancel
    settle();
    rig.chat->simulateCancelClick();
    settle();
    auto late = std::move(rig.provider->lateFinished);
    ASSERT_TRUE(late != nullptr);
    rig.pressBuildAgain();
    synth::AIProvider::AIResponse cancelled;
    cancelled.error.kind = synth::AIProvider::AIErrorKind::Cancelled;
    late(cancelled);
    settle();
    EXPECT_EQ(rig.session()->phase, Phase::building);
    rig.finish(kEnvelope);
    EXPECT_EQ(rig.session()->phase, Phase::built);
}

TEST_F(AIChatComponentTest, BuildAgainOnAnExpiredPlanPlansAgainOnceAndDoesNotLoop) {
    BuildRig rig;
    rig.failBuild();
    rig.pressBuildAgain();
    synth::AIProvider::AIResponse expired;
    expired.error.kind = synth::AIProvider::AIErrorKind::Schema;
    expired.error.httpStatus = 400;
    expired.error.code = "PLAN_EXPIRED";
    auto finished = std::move(rig.provider->onFinished);
    rig.provider->onFinished = nullptr;
    finished(expired);
    settle();
    settle();
    EXPECT_EQ(rig.buildsSent(), 2);
    EXPECT_EQ(rig.provider->planBodies.size(), 2u);
    EXPECT_EQ(rig.session()->phase, Phase::ready);
    ASSERT_NE(rig.planCard(), nullptr);
    EXPECT_TRUE(rig.planCard()->noticeTextForTesting().startsWith("That plan had timed out"));
}

TEST_F(AIChatComponentTest, ARefusedSongIsAppliedAgainForFree) {
    BuildRig rig;
    rig.host.failOnBuild = 1;
    rig.planAndBuild();
    rig.finish(kTrackEnvelope);
    ASSERT_EQ(rig.session()->phase, Phase::failed);
    ASSERT_NE(rig.buildCard(), nullptr);
    ASSERT_TRUE(rig.buildCard()->buildAgainShownForTesting());
    auto& applyAgain = rig.buildCard()->applyAgainButtonForTesting();
    ASSERT_TRUE(applyAgain.isVisible());
    const auto routes = rig.provider->routes.size();
    applyAgain.triggerClick();
    settle();
    EXPECT_EQ(rig.provider->routes.size(), routes) << "nothing is sent or charged";
    EXPECT_EQ(rig.session()->phase, Phase::built);
    EXPECT_EQ(rig.doc.getTracks().size(), 1u);
    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_FALSE(rig.buildCard()->buildAgainShownForTesting());
}

TEST_F(AIChatComponentTest, ASongRefusedTwiceSaysSoAndKeepsBothChoices) {
    BuildRig rig;
    rig.planAndBuild();
    rig.finish(R"({"mode":"merge","nodes":[{"id":1,"type":"NoSuchModule"}],"connections":[]})");
    ASSERT_EQ(rig.session()->phase, Phase::failed);
    ASSERT_NE(rig.buildCard(), nullptr);
    rig.buildCard()->applyAgainButtonForTesting().triggerClick();
    settle();
    ASSERT_NE(rig.buildCard(), nullptr);
    EXPECT_EQ(rig.buildCard()->applyAgainNoteForTesting(),
              juce::String("Still could not be added. Nothing was spent."));
    EXPECT_TRUE(rig.buildCard()->buildAgainShownForTesting());
    EXPECT_EQ(rig.buildsSent(), 1);
}

TEST_F(AIChatComponentTest, CancellingARequestPutsTheTypedWordsBackInTheBox) {
    SongRig rig;
    rig.provider->holdCapability = true;
    typeAndSend(rig, "make the bass darker");
    ASSERT_TRUE(rig.chat->isWaiting());
    EXPECT_TRUE(rig.chat->getInputFieldForTesting().isEmpty());
    rig.chat->simulateCancelClick();
    settle();
    EXPECT_EQ(rig.chat->getInputFieldForTesting().getText(), juce::String("make the bass darker"));
}

TEST_F(AIChatComponentTest, CancellingKeepsWhatWasTypedSinceAndRestoresTheReply) {
    SongRig rig;
    rig.send("dark drum and bass");
    auto& reply = rig.chat->cardReplyForTesting();
    const auto plan = reply.idAt(1);
    rig.provider->holdPlans = true;
    reply.begin(plan);
    typeAndSend(rig, "make it faster");
    rig.chat->simulateCancelClick();
    settle();
    EXPECT_EQ(rig.chat->getInputFieldForTesting().getText(), juce::String("make it faster"));
    EXPECT_EQ(reply.quoted(), plan);
}

TEST_F(AIChatComponentTest, ALocalServersLongErrorIsShownWholeWithoutTheErrorPrefix) {
    const juce::String error =
        "Could not reach the Remote provider at http://localhost:11434/v1/chat/completions. Check that the server is "
        "running, that the address is right and that no firewall blocks it, then try again.";
    SongRig rig;
    rig.service.setProvider(
        std::make_unique<ErrorProvider>(synth::AIProvider::AIErrorKind::Network, "Error: " + error));
    rig.chat->refreshModels();
    typeAndSend(rig, "make the bass darker");
    auto* view = rig.chat->noticeViewForTesting(rig.chat->getMessageCountForTesting() - 1);
    ASSERT_NE(view, nullptr);
    EXPECT_EQ(view->notice().body(), error);
    EXPECT_TRUE(view->allTextForTesting().contains(error));
}
