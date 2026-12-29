// What a pressed Recalculate leaves behind (docs/ai/edit-while-thinking.md): where its answer lands, the card it keeps
// when the answer is no plan, Try again after a failure, the things the message went with, who changed the project, and
// what another project takes away.
//
// Also without a mouse or with less motion: what a screen reader is told, Tab and Enter on Recalculate, and Reduce
// Motion.

#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "../../Layout/NativeWindowTestGuard.h"
#include "../../Layout/RealKeyDelivery.h"
#include "AI/LocalHistoryStore.h"
#include "AIChatComponentTestFixture.h"
#include "EditWatchRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"

using namespace edit_watch_rig;
using Kind = RecalculateNote::Kind;
namespace sc = synth::selectionctx;

namespace {

// Names a module this project never had: refused whatever the user does.
constexpr const char* kNeverFits = R"({"mode":"merge","nodes":[],"connections":[{"src":9001,"dst":9002}]})";

struct RecalcRig : WatchRig {
    using WatchRig::WatchRig;

    juce::String oscPlan() const {
        return R"({"mode":"merge","nodes":[{"id":)" + juce::String(osc) +
               R"(,"type":"Oscillator","params":{"level":0.3}}],"connections":[]})";
    }
    // A card whose answer cannot be used, because the Filter went while it was made.
    void unusableCard() {
        ask();
        deleteModule(filter);
        answer(filterPlan());
        ASSERT_NE(note(), nullptr);
        ASSERT_EQ(note()->kind(), Kind::unusable);
    }
    void fail() {
        ASSERT_TRUE(provider->held != nullptr);
        synth::AIProvider::AIResponse response;
        response.error.kind = synth::AIProvider::AIErrorKind::Timeout;
        response.error.message = "No answer";
        std::exchange(provider->held, nullptr)(response);
        synth::test::flushMessageQueue(300);
    }
    synth::AIChatNotice* failure() {
        for (size_t i = messages(); i-- > 0;)
            if (auto* view = rig.chat->noticeViewForTesting(i))
                return view;
        return nullptr;
    }
    void tryAgain() {
        ASSERT_NE(failure(), nullptr);
        failure()->primaryButtonForTesting().triggerClick();
        synth::test::flushMessageQueue(300);
    }
    juce::String text(size_t index) { return rig.chat->getMessageTextForTesting(index); }
    bool card(size_t index) { return rig.chat->hasEditPlanCardForTesting(index); }
    auto& chips() { return rig.chat->selectionForTesting(); }
    // An applied card keeps its Apply button, hidden, so the next card's is not the first one by that title.
    void pressShownApply() {
        for (auto* found : rig.findTitled("Apply edit plan"))
            if (auto* apply = dynamic_cast<juce::Button*>(found); apply != nullptr && apply->isVisible()) {
                apply->onClick();
                synth::test::flushMessageQueue(100);
                return;
            }
        FAIL() << "no card shows Apply edit plan";
    }
};

} // namespace

TEST_F(AIChatComponentTest, TryAgainAfterAFailedRecalculateRecalculatesTheSameCard) {
    RecalcRig t(/*signedIn=*/true);
    t.unusableCard();
    t.recalculate();
    t.fail();
    ASSERT_NE(t.failure(), nullptr);
    EXPECT_EQ(t.price(), "Free") << "the card has its offer back";

    t.tryAgain();
    ASSERT_EQ(t.provider->requests.size(), 3u);
    EXPECT_TRUE(t.marked(2)) << "it still replaces an answer that could not be used";
    EXPECT_EQ(t.failure(), nullptr);
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::recalculating) << "the card itself is being recalculated";
    t.answer(t.oscPlan());
    EXPECT_EQ(t.messages(), 2u) << "the request and the new card, no second offer";
    EXPECT_EQ(t.note(), nullptr);
}

TEST_F(AIChatComponentTest, TryAgainSendsNothingOnceTheEditWasPutBack) {
    RecalcRig t(/*signedIn=*/true);
    t.unusableCard();
    t.recalculate();
    t.fail();
    ASSERT_TRUE(t.rig.host.undo.undo());
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.button("Apply edit plan") != nullptr; }));
    t.tryAgain();
    EXPECT_EQ(t.provider->requests.size(), 2u) << "the card can be applied as it is";
    EXPECT_EQ(t.failure(), nullptr);
    EXPECT_EQ(t.messages(), 2u);
}

TEST_F(AIChatComponentTest, RecalculateSendsWhatTheMessageWentWithAsItIsNow) {
    bool changed = false;
    sc::Snapshot selected;
    RecalcRig t(/*signedIn=*/true);
    t.chips().pins.hooks.resolve = [&changed](const sc::Part& part) -> std::optional<sc::Part> {
        if (changed && (part.id == "card:1:cutoff" || part.id == "node:gone"))
            return std::nullopt;
        auto now = part;
        if (changed && part.id == "node:kept")
            now.full = "Velvet";
        return now;
    };
    auto knob = *sc::pinnedPart("Cutoff on Squelch");
    knob.id = "card:1:cutoff";
    auto cards = *sc::cardsPart({"Gravel", "Silk"});
    cards.items = {{sc::Kind::cards, "Gravel", 0, {}, "node:gone"}, {sc::Kind::cards, "Silk", 0, {}, "node:kept"}};
    sc::add(selected, cards);
    t.rig.chat->setSelectionProvider([&selected] { return selected; });
    t.chips().poll();
    t.rig.chat->askAboutSelection({knob});
    t.unusableCard();
    for (const char* name : {"Squelch", "Gravel", "Silk"})
        ASSERT_TRUE(t.provider->requests[0].contains(name)) << name;

    changed = true;
    t.recalculate();
    ASSERT_EQ(t.provider->requests.size(), 2u);
    EXPECT_FALSE(t.provider->requests[1].contains("Squelch")) << "a deleted knob is not named";
    EXPECT_FALSE(t.provider->requests[1].contains("Gravel")) << "nor one deleted card of two";
    EXPECT_FALSE(t.provider->requests[1].contains("Silk"));
    EXPECT_TRUE(t.provider->requests[1].contains("Velvet")) << "the other card, by the name it has now";
    EXPECT_EQ(t.chips().sentIds().joinIntoString(","), "node:kept");
}

TEST_F(AIChatComponentTest, ARecalculatedOlderCardIsReplacedWhereItStands) {
    RecalcRig t(/*signedIn=*/true);
    t.unusableCard();
    const juce::String longAnswer = juce::String::repeatedString("What kind of sound do you have in mind? ", 60);
    for (int i = 0; i < 8; ++i) {
        t.ask("what goes well with a bass?");
        t.answer(longAnswer);
    }
    ASSERT_EQ(t.messages(), 18u);
    t.rig.chat->scrollMessagesToForTesting(1 << 20);
    ASSERT_GT(t.rig.chat->getMessageViewTopForTesting(), 700) << "the card is well above the end of the list";
    t.rig.chat->scrollMessagesToForTesting(0);

    t.recalculate();
    EXPECT_LT(t.rig.chat->getMessageViewTopForTesting(), 500) << "the card stays in view while it waits";
    t.answer(t.oscPlan());
    ASSERT_EQ(t.messages(), 18u);
    EXPECT_TRUE(t.card(1)) << "the new card stands where the old one was";
    EXPECT_FALSE(t.card(17));
    EXPECT_EQ(t.text(17).trim(), longAnswer.trim());
    EXPECT_NE(t.button("Apply edit plan"), nullptr);
    EXPECT_LT(t.rig.chat->getMessageViewTopForTesting(), 500) << "and is in view, not the end of the chat";

    const auto saved = synth::LocalHistoryStore::list(t.rig.historyDir);
    ASSERT_EQ(saved.size(), 1u);
    synth::LocalConversation conversation;
    ASSERT_TRUE(synth::LocalHistoryStore::get(t.rig.historyDir, saved[0].id, conversation));
    ASSERT_EQ(conversation.messages.size(), 18u);
    EXPECT_TRUE(conversation.messages[1].content.contains("Oscillator")) << "saved in the same order";
}

TEST_F(AIChatComponentTest, AnAnswerWithNoPlanLeavesTheCardItWasToReplace) {
    RecalcRig t(/*signedIn=*/true);
    t.unusableCard();
    t.ask("what is an LFO?");
    t.answer("A slow wave.");
    t.recalculate();
    t.answer("Which sound should I change instead?");
    ASSERT_EQ(t.messages(), 5u);
    EXPECT_TRUE(t.card(1));
    EXPECT_EQ(t.text(2), "Which sound should I change instead?") << "under the card it answers";
    EXPECT_EQ(t.text(4), "A slow wave.");
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::unusable) << "the card has its offer back";
    EXPECT_EQ(t.price(), "Free");
}

TEST_F(AIChatComponentTest, ARefusedRecalculationKeepsTheCardUntilAPlanFits) {
    for (const bool retryFits : {false, true}) {
        RecalcRig t(/*signedIn=*/true);
        t.unusableCard();
        t.recalculate();
        t.answer(kNeverFits);
        ASSERT_EQ(t.provider->requests.size(), 3u) << "the refusal is not the user's doing: the automatic retry";
        EXPECT_EQ(t.messages(), 3u);
        t.answer(retryFits ? t.oscPlan() : juce::String(kNeverFits));
        EXPECT_EQ(t.provider->requests.size(), 3u);
        EXPECT_EQ(t.messages(), retryFits ? 3u : 4u);
        EXPECT_EQ(t.note() != nullptr, !retryFits) << "only a plan that fits takes the card's place";
        EXPECT_EQ(t.button("Apply edit plan") != nullptr, retryFits);
        if (t.note() != nullptr) {
            EXPECT_EQ(t.note()->kind(), Kind::unusable);
        }
    }
}

TEST_F(AIChatComponentTest, SignedOutARecalculationIsNeverSentAsAFreeRetry) {
    RecalcRig t(/*signedIn=*/false);
    t.unusableCard();
    EXPECT_EQ(t.price(), "Uses 1");
    t.recalculate();
    ASSERT_EQ(t.provider->requests.size(), 2u);
    EXPECT_FALSE(t.marked(1));
}

TEST_F(AIChatComponentTest, WhatAnotherCardChangedIsNotSaidToBeTheUsersEdit) {
    RecalcRig t;
    t.ask();
    t.answer(t.filterPlan(800.0));
    t.ask("open the filter");
    t.answer(t.filterPlan(3000.0));
    t.press("Apply edit plan");
    const double applied = param(t.node(t.filter), "cutoff");
    ASSERT_GT(std::abs(applied - 2000.0), 100.0) << "one card is applied";
    t.pressShownApply(); // the other card
    EXPECT_EQ(param(t.node(t.filter), "cutoff"), applied) << "asked about first";
    EXPECT_EQ(t.line(), "Filter changed after this answer. Recalculate with the change?");
}

TEST_F(AIChatComponentTest, AnEditOfTheUsersBesideACardsIsSaidToBeTheirs) {
    RecalcRig t;
    t.ask();
    t.answer(t.filterPlan(800.0));
    t.ask("open the filter");
    t.answer(t.filterPlan(3000.0));
    t.press("Apply edit plan");
    t.turn(t.filter, "cutoff", 5000.0);
    t.pressShownApply();
    EXPECT_EQ(t.line(), "You changed Filter after this answer. Recalculate with your change?");
}

TEST_F(AIChatComponentTest, ACardAppliedWhileAnAnswerIsMadeIsNotTheUsersEditEither) {
    RecalcRig t;
    t.ask();
    t.answer(t.filterPlan(800.0));
    t.ask("open the filter");
    t.press("Apply edit plan");
    ASSERT_NEAR(param(t.node(t.filter), "cutoff"), 800.0, 1.0);
    t.answer(t.filterPlan(3000.0));
    EXPECT_EQ(t.line(), "Filter changed while I was working. Recalculate with the change?");
}

// Its Try again would send the ids of things the open project does not have.
TEST_F(AIChatComponentTest, AFailedRequestDoesNotFollowIntoAnotherProject) {
    for (const bool opened : {true, false}) { // Open, and New or a preset
        RecalcRig t(/*signedIn=*/true);
        auto knob = *sc::pinnedPart("Cutoff on Squelch");
        knob.id = "card:1:cutoff";
        t.rig.chat->askAboutSelection({knob});
        t.ask();
        t.fail();
        ASSERT_NE(t.failure(), nullptr);
        ASSERT_EQ(t.chips().sentIds().size(), 1);
        if (opened) {
            t.rig.chat->setProjectLoading(true);
            t.rig.chat->setProjectLoading(false);
        } else {
            t.chips().projectReplaced();
        }
        synth::test::flushMessageQueue(100);
        EXPECT_EQ(t.failure(), nullptr);
        EXPECT_EQ(t.messages(), 1u) << "the request itself stays in the chat";
        EXPECT_TRUE(t.chips().sentIds().isEmpty());
    }
}

TEST_F(AIChatComponentTest, TheWaitingNoteAndTheOfferAreSaidToAScreenReader) {
    WatchRig t;
    t.ask();
    t.turn(t.filter, "cutoff", 5000.0);
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.note(true) != nullptr; }));
    EXPECT_EQ(RecalculateNote::lastAnnouncementForTest(), t.note(true)->line());
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(RecalculateNote::lastAnnouncementForTest(), t.line());
    EXPECT_TRUE(t.line().contains("Filter")) << t.line();
}

TEST_F(AIChatComponentTest, TabReachesRecalculateAndEnterPressesIt) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere())
        GTEST_SKIP() << "needs a display and a native window for real key delivery";
    namespace keys = synth::test::real_keys;
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    WatchRig t;
    juce::Component host;
    host.setSize(400, 700);
    host.addAndMakeVisible(*t.rig.chat);
    host.addToDesktop(0);
    host.setVisible(true);
    struct Off {
        juce::Component& h;
        ~Off() { h.removeFromDesktop(); }
    } offDesktop{host};

    t.ask();
    t.deleteModule(t.filter);
    t.answer(t.filterPlan());
    ASSERT_NE(t.note(), nullptr);
    auto& field = t.rig.chat->getInputFieldForTesting();
    ASSERT_TRUE(keys::takeFocus(field)) << "the caret is in the field";

    auto* recalculate = &t.note()->buttonForTesting();
    juce::StringArray visited;
    for (int i = 0; i < 30 && juce::Component::getCurrentlyFocusedComponent() != recalculate; ++i) {
        keys::deliver(field, juce::KeyPress(juce::KeyPress::tabKey));
        auto* now = juce::Component::getCurrentlyFocusedComponent();
        visited.add(now != nullptr ? now->getTitle() : juce::String("none"));
    }
    ASSERT_EQ(juce::Component::getCurrentlyFocusedComponent(), recalculate) << visited.joinIntoString(", ");
    EXPECT_TRUE(keys::deliver(*recalculate, keys::kReturn).handled);
    ASSERT_TRUE(synth::test::waitUntil([&] { return t.provider->requests.size() == 2u; }));
}

// Both places the note sits in: under the thinking row, then inside the card.
TEST_F(AIChatComponentTest, UnderReduceMotionTheNoteFadesAndNeverSlides) {
    for (const bool reduced : {false, true}) {
        SCOPED_TRACE(reduced ? "Reduce Motion" : "full motion");
        FadeAnimateGuard animate(reduced ? synth::ui::AnimationMode::reduced : synth::ui::AnimationMode::full);
        WatchRig t;
        const auto slides = [&](bool waiting) {
            auto* note = t.note(waiting);
            ASSERT_NE(note, nullptr);
            const int start = note->getY();
            EXPECT_FLOAT_EQ(note->getAlpha(), 0.0f) << "not there in one frame";
            synth::ui::FadeVisibility::stepAllForTest(0.5f);
            EXPECT_GT(note->getAlpha(), 0.0f);
            EXPECT_LT(note->getAlpha(), 1.0f);
            synth::ui::FadeVisibility::stepAllForTest(1.0f);
            EXPECT_FLOAT_EQ(note->getAlpha(), 1.0f);
            EXPECT_EQ(start - note->getY(), reduced ? 0 : RecalculateNote::kSlide);
        };
        t.ask();
        synth::ui::FadeVisibility::stepAllForTest(1.0f);
        t.turn(t.filter, "cutoff", 5000.0);
        ASSERT_TRUE(synth::test::waitUntil([&] { return t.note(true) != nullptr; }));
        slides(/*waiting=*/true);
        t.deleteModule(t.filter);
        t.answer(t.filterPlan());
        slides(/*waiting=*/false);
    }
}
