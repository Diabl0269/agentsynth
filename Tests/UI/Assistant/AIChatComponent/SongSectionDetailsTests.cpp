// A section block on either song card opens that section's details under the strip: by click and by keys, the same
// lines in the same order, closed again by the same block or Escape.
#include "../../../TestWait.h"
#include "SongChatRig.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/ReducedMotion.h"

using namespace synth;

namespace {

// Intro carries chords, a key and a note; Build carries only its tracks; Gap carries nothing; Drop has a key change.
const char* kSectionsPlan = R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Intro","bars":16,"energy":1,"chords":"Am","description":"a quiet pad","key":"A minor"},
                {"name":"Build","bars":8,"energy":3},
                {"name":"Gap","bars":1,"energy":2},
                {"name":"Drop","bars":32,"energy":5,"chords":"Am F","key":"C minor"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Build","Drop"]},
              {"name":"Pad","role":"pad","instrument":"Oscillator","sound":"x","sections":["Intro","Drop"]}],
    "lanes":[]},
    "price":{"units":5,"estimatedUsd":0.02},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}],"token":"tok"})";

// What a longer Length brings back here: Intro is gone.
const char* kWithoutIntro = R"({"plan":{"title":"Dark drum and bass","bpm":174,"key":"A minor","special":"",
    "sections":[{"name":"Drop","bars":64,"energy":5,"chords":"Am"}],
    "tracks":[{"name":"Kit","role":"drums","instrument":"Drum Kit","sound":"x","sections":["Drop"]}],"lanes":[]},
    "price":{"units":8,"estimatedUsd":0.03},"steps":[{"id":"track:Kit","kind":"track","label":"Kit sound"}],"token":"tok2"})";

const juce::StringArray kIntroRows{"Bars: 1-16 (16 bars)", "Feel: Sparse and quiet, like a breakdown",
                                   "Key: A minor",         "Chords: Am",
                                   "Plays: Pad",           "What: A quiet pad"};

SongSession sessionFor(SongSession::Phase phase) {
    SongSession session;
    session.requestText = "a song";
    juce::String error;
    songsteps::PlanReply reply;
    EXPECT_TRUE(songsteps::parsePlanReply(kSectionsPlan, reply, error)) << error;
    session.adoptPlan(reply, true);
    session.phase = phase;
    return session;
}

juce::MouseEvent clickAt(juce::Component& c) {
    const auto at = c.getLocalBounds().getCentre().toFloat();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &c, &c, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
}

void click(juce::Component& c) {
    const auto e = clickAt(c);
    c.mouseDown(e);
    c.mouseUp(e);
}

bool press(SongSectionStrip& strip, int code) { return strip.keyPressed(juce::KeyPress(code)); }

juce::String tipOf(juce::Component& c) { return dynamic_cast<juce::TooltipClient&>(c).getTooltip(); }

// The same walk on whichever card: click opens, another switches, the same closes, keys do all three.
void expectOpensByMouseAndKeys(SongSectionStrip& strip, SongSectionDetails& details, std::function<int()> cardHeight) {
    const int closed = cardHeight();
    EXPECT_FALSE(details.isVisible());
    const auto introTip = tipOf(*strip.block(0));
    ASSERT_FALSE(introTip.isEmpty());

    click(*strip.block(0));
    EXPECT_EQ(strip.openIndex(), 0);
    EXPECT_TRUE(details.isVisible());
    EXPECT_EQ(details.titleText(), "Intro");
    EXPECT_EQ(details.rowTexts(), kIntroRows);
    EXPECT_GT(details.getHeight(), 0);
    EXPECT_GT(cardHeight(), closed + details.getHeight()) << "the card makes room for the area and its gap";
    EXPECT_TRUE(tipOf(*strip.block(0)).isEmpty()) << "no hover tip on the open section";
    EXPECT_FALSE(tipOf(*strip.block(3)).isEmpty());
    EXPECT_TRUE(details.getDescription().contains("Chords: Am")) << details.getDescription();
    EXPECT_TRUE(strip.getDescription().contains("Details shown: Intro")) << strip.getDescription();

    click(*strip.block(3)); // another block switches in place
    EXPECT_EQ(strip.openIndex(), 3);
    EXPECT_EQ(details.titleText(), "Drop");
    EXPECT_EQ(details.rowTexts()[0], "Bars: 26-57 (32 bars)");
    EXPECT_EQ(tipOf(*strip.block(0)), introTip);

    click(*strip.block(3)); // the same block closes
    EXPECT_EQ(strip.openIndex(), -1);
    EXPECT_FALSE(details.isVisible());
    EXPECT_EQ(cardHeight(), closed);

    strip.setCurrent(0);
    EXPECT_TRUE(press(strip, juce::KeyPress::returnKey));
    EXPECT_EQ(details.titleText(), "Intro");
    EXPECT_TRUE(press(strip, juce::KeyPress::rightKey));
    EXPECT_EQ(details.titleText(), "Build") << "the details follow the arrows";
    EXPECT_EQ(details.rowTexts(), (juce::StringArray{"Bars: 17-24 (8 bars)", "Feel: To build up, like a pre-chorus",
                                                     "Key: A minor", "Plays: Kit"}));
    EXPECT_FALSE(press(strip, juce::KeyPress::spaceKey)) << "Space stays with the transport";
    EXPECT_TRUE(press(strip, juce::KeyPress::escapeKey));
    EXPECT_FALSE(details.isVisible());
    EXPECT_FALSE(press(strip, juce::KeyPress::escapeKey)) << "with nothing open Escape passes on";

    // Gap has nothing but a length and a level: it still opens, so the details follow the arrows across it.
    strip.setCurrent(1);
    EXPECT_TRUE(press(strip, juce::KeyPress::returnKey));
    EXPECT_TRUE(press(strip, juce::KeyPress::rightKey));
    EXPECT_EQ(details.titleText(), "Gap");
    EXPECT_EQ(details.rowTexts(), (juce::StringArray{"Bars: 25 (1 bar)", "Feel: Light, like a verse", "Key: A minor"}));
    EXPECT_TRUE(press(strip, juce::KeyPress::rightKey));
    EXPECT_EQ(details.titleText(), "Drop");
    EXPECT_TRUE(details.isVisible());
    EXPECT_TRUE(press(strip, juce::KeyPress::escapeKey));
}

struct MotionSeams {
    MotionSeams() {
        ui::FadeVisibility::setAnimateOffScreenForTest(true);
        ui::setAnimationMode(ui::AnimationMode::full);
    }
    ~MotionSeams() {
        ui::FadeVisibility::setAnimateOffScreenForTest(false);
        ui::setAnimationMode(ui::AnimationMode::followSystem);
    }
};

} // namespace

TEST(SongSectionDetails, OpensSwitchesAndClosesOnThePlanCard) {
    auto session = sessionFor(SongSession::Phase::ready);
    SongPlanCard card(session, {});
    card.onLayoutChanged = [&card] { card.setSize(320, card.getRequiredHeight(320)); };
    card.setSize(320, card.getRequiredHeight(320));
    expectOpensByMouseAndKeys(card.sectionStripForTesting(), card.sectionDetailsForTesting(),
                              [&card] { return card.getRequiredHeight(320); });
}

TEST(SongSectionDetails, OpensSwitchesAndClosesOnTheFinishedCard) {
    auto session = sessionFor(SongSession::Phase::built);
    BuildStepsCard card(session, {});
    card.onLayoutChanged = [&card] { card.setSize(320, card.getRequiredHeight(320)); };
    card.setSize(320, card.getRequiredHeight(320));
    auto& summary = card.summaryForTesting();
    expectOpensByMouseAndKeys(summary.sectionStrip(), summary.sectionDetails(),
                              [&card] { return card.getRequiredHeight(320); });

    click(*summary.sectionStrip().block(0));
    card.refresh(); // the finished card refreshes on a theme change and on its session's news
    EXPECT_EQ(summary.sectionStrip().openIndex(), 0);
    EXPECT_EQ(summary.sectionDetails().titleText(), "Intro");
    EXPECT_GT(summary.trackDots().getY(), summary.sectionDetails().getBottom() - SongTrackDots::kCell / 2);
}

TEST(SongSectionDetails, TheKeyboardTipIsHiddenForTheOpenSection) {
    auto session = sessionFor(SongSession::Phase::built);
    juce::Component window;
    window.setSize(500, 600);
    ui::AppTooltipWindow tips(&window);
    BuildStepsCard card(session, {});
    window.addAndMakeVisible(card);
    card.setBounds(40, 40, 320, card.getRequiredHeight(320));
    auto& strip = card.summaryForTesting().sectionStrip();

    strip.focusGained(juce::Component::focusChangedByTabKey);
    EXPECT_FALSE(tips.focusTipText().isEmpty());
    press(strip, juce::KeyPress::returnKey);
    EXPECT_TRUE(tips.focusTipText().isEmpty());
    press(strip, juce::KeyPress::rightKey);
    EXPECT_TRUE(tips.focusTipText().isEmpty()) << "the details follow, so no tip";
    EXPECT_TRUE(tips.getTipFor(*strip.block(1)).isEmpty());
}

TEST(SongSectionDetails, AChatRedrawKeepsTheOpenSection) {
    song_chat_rig::SongRig rig("SongSectionDetailsRedraw");
    ASSERT_TRUE(rig.chat->showSongCardForTesting(kSectionsPlan, "plan", 0, 0, {}, {}));
    click(*rig.planCard()->sectionStripForTesting().block(3));
    const auto first = rig.chat->getMessageCountForTesting() - 1;
    ASSERT_TRUE(rig.chat->showSongCardForTesting(kSectionsPlan, "plan", 0, 0, {}, {})); // rebuilds every bubble
    auto* rebuilt = dynamic_cast<SongPlanCard*>(rig.chat->getSongCardForTesting(first));
    ASSERT_NE(rebuilt, nullptr);
    EXPECT_EQ(rebuilt->sectionStripForTesting().openIndex(), 3);
    EXPECT_EQ(rebuilt->sectionDetailsForTesting().titleText(), "Drop");
    EXPECT_TRUE(rebuilt->sectionDetailsForTesting().isVisible());
    EXPECT_EQ(rig.planCard()->sectionStripForTesting().openIndex(), -1) << "each card keeps its own";
}

TEST(SongSectionDetails, ANewLengthThatRemovesTheOpenSectionClosesItAndShowsTheNewSections) {
    song_chat_rig::SongRig rig("SongSectionDetailsReplan");
    rig.provider->planAnswers = {kSectionsPlan, kWithoutIntro};
    rig.send("make a song");
    auto* card = rig.planCard();
    ASSERT_NE(card, nullptr);
    click(*card->sectionStripForTesting().block(0));
    ASSERT_TRUE(card->sectionDetailsForTesting().isVisible());

    card->chooseForTesting(2, 1);
    ASSERT_TRUE(synth::test::waitUntil([&] { return card->sectionSegmentCount() == 1; }));
    ASSERT_EQ(rig.planCard(), card) << "a re-plan keeps the card";
    EXPECT_EQ(card->sectionSegmentCount(), 1);
    EXPECT_EQ(card->sectionStripForTesting().openIndex(), -1);
    EXPECT_FALSE(card->sectionDetailsForTesting().isOpen());
    EXPECT_FALSE(card->detailsTextForTesting().contains("Intro")) << card->detailsTextForTesting();
    bool chipsSeen = false;
    for (auto* child : card->getChildren())
        if (child->getTitle() == "Instruments") {
            chipsSeen = true;
            EXPECT_EQ(child->getDescription(), "Kit");
        }
    EXPECT_TRUE(chipsSeen);
}

TEST(SongSectionDetails, ItGrowsAndFoldsWithTheCardAndCrossFadesASwitch) {
    MotionSeams seams;
    auto session = sessionFor(SongSession::Phase::built);
    BuildStepsCard card(session, {});
    card.onLayoutChanged = [&card] { card.setSize(320, card.getRequiredHeight(320)); };
    card.setSize(320, card.getRequiredHeight(320));
    ui::FadeVisibility::stepAllForTest(1.0f);
    auto& strip = card.summaryForTesting().sectionStrip();
    auto& details = card.summaryForTesting().sectionDetails();
    const int closed = card.getHeight();

    click(*strip.block(0));
    EXPECT_EQ(card.getHeight(), closed) << "nothing lands in one frame";
    ui::FadeVisibility::stepAllForTest(0.5f);
    const int half = card.getHeight();
    EXPECT_GT(half, closed);
    ui::FadeVisibility::stepAllForTest(1.0f);
    const int open = card.getHeight();
    EXPECT_GT(open, half);

    click(*strip.block(1)); // Build has fewer lines: the height glides
    EXPECT_EQ(card.getHeight(), open);
    details.stepSwitchForTest(1.0f);
    EXPECT_LT(card.getHeight(), open);

    click(*strip.block(1));
    ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_GT(card.getHeight(), closed);
    EXPECT_EQ(details.titleText(), "Build") << "the words stay while it folds";
    ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(card.getHeight(), closed);
}

TEST(SongSectionDetails, ASectionWithNoKeyOfItsOwnShowsTheSongsKeyWhenThereIsOne) {
    songsteps::SongPlan plan;
    songsteps::PlanSection own, none;
    own.name = "Drop";
    own.key = "C minor";
    none.name = "Build";
    plan.sections = {own, none};
    const auto keyOf = [&plan](int index) -> juce::String {
        for (const auto& row : songsteps::sectionDetailRows(plan, index))
            if (row.label == "Key")
                return row.value;
        return "no line";
    };
    EXPECT_EQ(keyOf(1), "no line");
    plan.key = "A minor";
    EXPECT_EQ(keyOf(0), "C minor");
    EXPECT_EQ(keyOf(1), "A minor");
}

TEST(SongSectionDetails, TheHoverWashAndTheOpenOutlineEase) {
    MotionSeams seams;
    for (const auto look : {SongSectionStrip::Look::Blocks, SongSectionStrip::Look::Bar}) {
        auto session = sessionFor(SongSession::Phase::ready);
        SongSectionStrip strip(look);
        strip.setPlan(session.reply.plan);
        strip.setSize(320, 34);
        const auto e = clickAt(*strip.block(0));

        strip.block(0)->mouseEnter(e);
        EXPECT_FLOAT_EQ(strip.hoverAmount(0), 0.0f) << "nothing lands in one frame";
        ui::FadeAmount::stepAllForTest(0.5f);
        EXPECT_FLOAT_EQ(strip.hoverAmount(0), 0.5f);
        ui::FadeAmount::stepAllForTest(1.0f);
        EXPECT_FLOAT_EQ(strip.hoverAmount(0), 1.0f);
        strip.block(0)->mouseExit(e);
        ui::FadeAmount::stepAllForTest(0.5f);
        EXPECT_FLOAT_EQ(strip.hoverAmount(0), 0.5f);
        ui::FadeAmount::stepAllForTest(1.0f);

        click(*strip.block(0));
        EXPECT_FLOAT_EQ(strip.openAmount(0), 0.0f);
        ui::FadeAmount::stepAllForTest(1.0f);
        EXPECT_FLOAT_EQ(strip.openAmount(0), 1.0f);
        click(*strip.block(3)); // the outline leaves one block while it arrives on the other
        ui::FadeAmount::stepAllForTest(0.5f);
        EXPECT_FLOAT_EQ(strip.openAmount(0), 0.5f);
        EXPECT_FLOAT_EQ(strip.openAmount(3), 0.5f);

        SongSectionStrip rebuilt(look);
        rebuilt.setPlan(session.reply.plan);
        rebuilt.restoreOpen(strip.openRef());
        EXPECT_FLOAT_EQ(rebuilt.openAmount(3), 1.0f) << "a card rebuilt by the chat shows it at once";
    }
}

TEST(SongSectionDetails, ReduceMotionOnlyFades) {
    MotionSeams seams;
    ui::setAnimationMode(ui::AnimationMode::reduced);
    auto session = sessionFor(SongSession::Phase::built);
    BuildStepsCard card(session, {});
    card.onLayoutChanged = [&card] { card.setSize(320, card.getRequiredHeight(320)); };
    card.setSize(320, card.getRequiredHeight(320));
    ui::FadeVisibility::stepAllForTest(1.0f);
    auto& strip = card.summaryForTesting().sectionStrip();
    auto& details = card.summaryForTesting().sectionDetails();
    const int closed = card.getHeight();

    click(*strip.block(0));
    const int atStart = card.getHeight();
    EXPECT_GT(atStart, closed) << "the room is there at once";
    EXPECT_LT(details.getAlpha(), 0.5f);
    ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(card.getHeight(), atStart);

    click(*strip.block(0));
    ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_EQ(card.getHeight(), atStart);
    ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_EQ(card.getHeight(), closed);
}
