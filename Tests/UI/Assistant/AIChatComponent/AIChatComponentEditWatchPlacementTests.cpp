// An edit made while the AI is working, for a plan whose new part meets music (docs/ai/edit-while-thinking.md): the
// edits that count are those of the place the plan goes to, the note and the choice outlive each other, and a plan that
// waits for the person never applies by itself.
#include "../../../TestWait.h"
#include "AIChatComponentTestFixture.h"
#include "EditWatchRig.h"
#include "PlaceRowRig.h"
#include "UI/Assistant/AIChatComponent/AIChatNotice.h"

using namespace edit_watch_rig;
using namespace place_row_rig;
using Kind = RecalculateNote::Kind;

namespace {

// Drums play bars 5-8, and the answers put a drum part there.
struct PlacedRig : WatchRig {
    PlacedRig() {
        setAutoApply(rig.props, false);
        const auto first = rig.service.applyProjectEdit(juce::JSON::parse(drumPlan(16, 16, 36)));
        EXPECT_TRUE(first.ok) << first.message;
    }
    ~PlacedRig() { setAutoApply(rig.props, false); }

    // A drum part in bars 5-8 and the Filter closed, in one plan.
    juce::String bothPlan() const {
        const auto ops = drumPlan(16, 16, 50).fromFirstOccurrenceOf(R"("timelineOps":)", true, false);
        return filterPlan().dropLastCharacters(1) + "," + ops;
    }
    void addToDrums() {
        const auto added = rig.service.applyProjectEdit(juce::JSON::parse(drumPlan(64, 16, 40, false)));
        ASSERT_TRUE(added.ok) << added.message;
    }
    void deleteDrums() {
        edit([&] {
            for (const auto& track : rig.doc.getTracks())
                if (track.name == "Drums") {
                    rig.doc.removeTrack(track.id);
                    return;
                }
        });
    }
    synth::PlaceRow& row() { return *lastRow(*rig.chat); }
    juce::String drums() { return musicOf(rig.doc, "Drums"); }
    // What the newest card says the plan does.
    juce::String cardText() {
        juce::String text;
        for (auto* c : allOf<juce::Component>(*rig.chat))
            if (c->getComponentID() == "planPreviewText")
                text = c->getDescription();
        return text;
    }
};

const juce::String kReplaces = "Clears bars 5-8 on Drums, then puts the new part there";
const juce::String kMerges = "New notes play together with yours on Drums, with your sound";
const juce::String kSecondTrack = "A second track Drums 2 will be added";

} // namespace

TEST_F(AIChatComponentTest, APlanThatUsesWhatTheUserChangedDoesNotApplyByItself) {
    for (const bool edited : {false, true}) {
        PlacedRig t;
        setAutoApply(t.rig.props, true);
        t.ask();
        if (edited)
            t.turn(t.filter, "cutoff", 5000.0);
        t.answer(t.filterPlan());
        EXPECT_NEAR(param(t.node(t.filter), "cutoff"), edited ? 5000.0 : 800.0, 2.0);
        EXPECT_EQ(t.note() != nullptr, edited);
        EXPECT_EQ(t.button("Undo edit plan") != nullptr, !edited) << "without the edit the setting applies it";
        if (edited)
            EXPECT_NE(t.button("Apply edit plan anyway"), nullptr) << "the plan waits for the person";
    }
}

TEST_F(AIChatComponentTest, OnlyTheTrackThePlanGoesToCounts) {
    PlacedRig t;
    t.ask("write a drum part");
    t.addToDrums();
    t.answer(drumPlan(16, 16, 50));
    ASSERT_TRUE(asks(*t.rig.chat));
    EXPECT_EQ(t.row().lineText(), kSecondTrack);
    EXPECT_EQ(t.note(), nullptr) << "a second track leaves the edited Drums alone";

    pickByKeys(t.row(), 1);
    ASSERT_NE(t.note(), nullptr) << "Replace writes over the track that was edited";
    EXPECT_EQ(t.line(), "You changed Drums while I was working. Recalculate with your change?");
    EXPECT_NE(t.button("Apply edit plan anyway"), nullptr);
    pickByKeys(t.row(), 1);
    ASSERT_NE(t.note(), nullptr) << "and Merge adds to it";

    pickByKeys(t.row(), -2);
    synth::test::flushMessageQueue(400);
    EXPECT_EQ(t.note(), nullptr);
    EXPECT_NE(t.button("Apply edit plan"), nullptr);
    EXPECT_EQ(t.provider->requests.size(), 1u) << "no choice asks the AI again";
}

TEST_F(AIChatComponentTest, ChangingThePlaceKeepsTheOffer) {
    PlacedRig t;
    t.ask("write a drum part and close the filter");
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.bothPlan());
    const juce::String line = "You changed Filter while I was working. Recalculate with your change?";
    ASSERT_EQ(t.line(), line);
    for (const auto& place : {kReplaces, kMerges}) {
        pickByKeys(t.row(), 1);
        EXPECT_EQ(t.row().lineText(), place);
        EXPECT_EQ(t.line(), line);
    }
    t.press("Apply edit plan anyway");
    EXPECT_EQ(t.drums(), "16:36 16:50") << "applied in the place that was picked";
    EXPECT_NEAR(param(t.node(t.filter), "cutoff"), 800.0, 2.0);
}

TEST_F(AIChatComponentTest, AnAnswerThatCannotBeUsedNamesBarsAndCanStillBeMoved) {
    PlacedRig t;
    t.ask("write a drum part and close the filter");
    t.deleteModule(t.filter);
    t.answer(t.bothPlan());
    ASSERT_NE(t.note(), nullptr);
    EXPECT_EQ(t.note()->kind(), Kind::unusable);
    for (int i = 0; i < 2; ++i) {
        EXPECT_TRUE(t.cardText().contains("bars 5-8")) << t.cardText();
        EXPECT_FALSE(t.cardText().contains("16-32")) << t.cardText();
        EXPECT_EQ(t.line(), "You deleted Filter while I was working. Recalculate without it?");
        EXPECT_NE(t.button("Apply is off"), nullptr);
        pickByKeys(t.row(), 1);
        EXPECT_EQ(t.row().lineText(), i == 0 ? kReplaces : kMerges);
    }
    EXPECT_EQ(t.drums(), "16:36");
}

TEST_F(AIChatComponentTest, RecalculatingKeepsThePlaceThatWasPicked) {
    const std::vector<std::pair<bool, bool>> cases = {{false, false}, {true, false}, {true, true}};
    for (const auto& [picked, fails] : cases) {
        PlacedRig t;
        t.ask("write a drum part and close the filter");
        t.turn(t.filter, "cutoff", 5000.0);
        t.answer(t.bothPlan());
        if (picked)
            pickByKeys(t.row(), 1);
        t.recalculate();
        ASSERT_EQ(t.provider->requests.size(), 2u);
        if (fails) { // Try again recalculates the same card, place and all
            synth::AIProvider::AIResponse none;
            none.error.kind = synth::AIProvider::AIErrorKind::Timeout;
            std::exchange(t.provider->held, nullptr)(none);
            synth::test::flushMessageQueue(300);
            auto* notice = t.rig.chat->noticeViewForTesting(t.messages() - 1);
            ASSERT_NE(notice, nullptr);
            notice->primaryButtonForTesting().triggerClick();
            synth::test::flushMessageQueue(300);
            ASSERT_EQ(t.provider->requests.size(), 3u);
        }
        EXPECT_FALSE(asks(*t.rig.chat)) << "nothing to pick while the answer is on its way";
        t.answer(t.bothPlan());
        ASSERT_TRUE(asks(*t.rig.chat));
        EXPECT_EQ(t.row().lineText(), picked ? kReplaces : kSecondTrack);
        EXPECT_EQ(t.note(), nullptr);
    }
}

TEST_F(AIChatComponentTest, ARecalculatedAnswerWithNothingInItsWayAsksNothing) {
    PlacedRig t;
    t.ask("write a drum part and close the filter");
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.bothPlan());
    pickByKeys(t.row(), 1);
    t.deleteDrums();
    t.recalculate();
    if (t.provider->requests.size() ==
        1u) // the offer names the deleted track too now, so it is shown before it is sent
        t.recalculate();
    ASSERT_EQ(t.provider->requests.size(), 2u);
    t.answer(t.bothPlan());
    EXPECT_FALSE(asks(*t.rig.chat));
    t.press("Apply edit plan");
    EXPECT_EQ(t.drums(), "16:50");
}

// The answer takes the place of a card with a later request under it, which asked for something else.
TEST_F(AIChatComponentTest, ARecalculatedAnswerIsPlacedByItsOwnRequestsWords) {
    PlacedRig t;
    t.ask("replace my drums and close the filter");
    t.turn(t.filter, "cutoff", 5000.0);
    t.answer(t.bothPlan());
    ASSERT_EQ(t.row().lineText(), kReplaces);
    t.ask("layer something on top of my drums");
    t.answer("Sure, what kind of sound?");
    t.recalculate();
    ASSERT_EQ(t.provider->requests.size(), 3u);
    t.answer(t.bothPlan());
    ASSERT_TRUE(asks(*t.rig.chat));
    EXPECT_EQ(t.row().lineText(), kReplaces);
}

// "Merge into Drums" with Drums gone would otherwise make a new track without a word.
TEST_F(AIChatComponentTest, DeletingTheTrackThePlanMergesIntoIsAskedAboutAtApply) {
    PlacedRig t;
    t.ask("write a drum part");
    t.answer(drumPlan(16, 16, 50));
    pickByKeys(t.row(), 2);
    t.deleteDrums();
    t.press("Apply edit plan");
    EXPECT_EQ(t.drums(), "no track") << "nothing was applied";
    EXPECT_EQ(t.line(), "You deleted Drums after this answer. Recalculate without it?");
    t.press("Apply edit plan anyway");
    EXPECT_EQ(t.drums(), "16:50");
}
