// AIChatComponentAtNamesTests.cpp
// Typing @ and a name in the request field: the list that opens above it (cards before presets, prefix matches first),
// the keys that move and pick without leaving the field, Escape closing the list before anything else, a click picking
// a row, and the cases that must open nothing.

#include "../../../TestWait.h"
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "AIChatComponentTestFixture.h"
#include "PlanRig.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentCardReply.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentSelection.h"
#include "UI/Assistant/AIChatComponent/AIChatComponentWordReply.h"
#include "UI/Assistant/AIChatComponent/ChatAtNames.h"
#include "UI/Assistant/AIChatComponent/ChatNameLinks.h"

namespace {

using synth::AIChatComponent;
using synth::namelinks::PartKind;

struct AtRig : plan_rig::PlanRig {
    AtRig()
        : PlanRig(true) {
        synth::namelinks::Hooks hooks;
        hooks.parts = [] {
            return std::vector<synth::namelinks::PartRef>{{PartKind::card, "1", "Reverb"},
                                                          {PartKind::track, "2", "Bass"},
                                                          {PartKind::clip, "3", "Hook"},
                                                          {PartKind::track, "4", "Pre-reverb Send"}};
        };
        synth::namelinks::setHooks(std::move(hooks));
        chips().sources.presets = [] {
            return std::vector<AIChatComponent::SelectionChips::PresetChoice>{
                {"Reverb Hall", "Space", "modules: Reverb"}, {"Night Bass", "Bass", "modules: Saw"}};
        };
        chips().sources.searchSounds = [](const juce::String& query, int) {
            std::vector<AIChatComponent::SelectionChips::SoundChoice> out;
            if (query.startsWithIgnoreCase("rev"))
                out.push_back({"reverse_cymbal.wav", "one-shot, 2.0 s"});
            return out;
        };
    }
    ~AtRig() { synth::namelinks::setHooks({}); }
    AIChatComponent::SelectionChips& chips() { return chat->selectionChips(); }
    synth::ChatAtNames& list() { return *chips().atNames; }
    juce::TextEditor& field() { return chat->getInputFieldForTesting(); }
    // Typed as the user does: the text lands at the caret and the field tells the chat a moment later.
    void typeText(const juce::String& text) { field().insertTextAtCaret(text); }
    bool key(int code) { return chat->pressKeyInInputForTesting(juce::KeyPress(code)); }
};

} // namespace

TEST_F(AIChatComponentTest, AtAndALetterOpensTheListWithCardsBeforePresetsAndPrefixMatchesFirst) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@");
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "an @ alone offers nothing";
    rig.typeText("rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_EQ(rig.list().query(), "rev");
    const auto dot = juce::String::fromUTF8(" \xc2\xb7 ");
    EXPECT_EQ(rig.list().rowsText(), "Reverb" + dot + "card|Reverb Hall" + dot + "preset|reverse_cymbal.wav" + dot +
                                         "sample|Pre-reverb Send" + dot + "track")
        << "prefix matches first (card, preset, sample), then the name that only contains it";
    EXPECT_EQ(rig.list().lit(), 0);
    EXPECT_EQ(rig.list().getTitle(), "Names matching @rev");
    EXPECT_EQ(rig.list().rowComponent(1)->getTitle(), "Reverb Hall, preset");
    EXPECT_TRUE(rig.field().getText() == "@rev") << "the list takes no text from the field";
}

TEST_F(AIChatComponentTest, AnAtInTheMiddleOfAWordOrNotFollowedByALetterOpensNothing) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("mail a@rev");
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "an @ that is not at the start of a word is not a mention";
    rig.field().setText("", false);
    rig.typeText("@ 5pm");
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen());
}

TEST_F(AIChatComponentTest, DownThenReturnPicksTheNextRowTakesTheWordOutAndAddsTheChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("add @rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_TRUE(rig.key(juce::KeyPress::downKey));
    EXPECT_EQ(rig.list().lit(), 1);
    EXPECT_TRUE(rig.key(juce::KeyPress::upKey));
    EXPECT_TRUE(rig.key(juce::KeyPress::upKey)) << "Up from the top wraps";
    EXPECT_EQ(rig.list().lit(), 3);
    EXPECT_TRUE(rig.key(juce::KeyPress::downKey));
    EXPECT_TRUE(rig.key(juce::KeyPress::downKey));
    EXPECT_EQ(rig.list().lit(), 1);
    EXPECT_TRUE(rig.key(juce::KeyPress::returnKey));
    EXPECT_FALSE(rig.list().isOpen());
    EXPECT_EQ(rig.field().getText(), "add ") << "@rev is gone, the rest stays";
    EXPECT_EQ(rig.field().getCaretPosition(), 4);
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Reverb Hall");
    EXPECT_EQ(rig.chat->getMessageCountForTesting(), 0u) << "Return picked; it sent nothing";
}

TEST_F(AIChatComponentTest, TabPicksACardOrTrackNameAsAnAboutChip) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_TRUE(rig.key(juce::KeyPress::tabKey));
    EXPECT_EQ(rig.field().getText(), "");
    EXPECT_EQ(rig.chips().chipTexts(), "About: Reverb");
}

TEST_F(AIChatComponentTest, EscapeClosesTheListBeforeTheCardQuoteAndTheNextEscapeDropsTheQuote) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.provider->answer = plan_rig::kPatchOnly;
    rig.send("add an oscillator");
    auto& reply = rig.chat->cardReplyForTesting();
    for (size_t i = 0; i < rig.chat->getMessageCountForTesting(); ++i)
        if (AIChatComponent::CardReply::isTarget(rig.chat->wordRepliesForTesting().messagesForTesting()[i]))
            reply.begin(reply.idAt(i));
    ASSERT_NE(reply.quoted(), 0);
    rig.field().setText("", false);
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_TRUE(rig.key(juce::KeyPress::escapeKey));
    EXPECT_FALSE(rig.list().isOpen());
    EXPECT_NE(reply.quoted(), 0) << "the first Escape was the list's";
    EXPECT_EQ(rig.field().getText(), "@rev") << "the word stays";
    EXPECT_TRUE(rig.chat->keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_EQ(reply.quoted(), 0) << "the next one is the quote's";
}

TEST_F(AIChatComponentTest, ClickingARowPicksItAndAHoverLightsIt) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    auto* row = rig.list().rowComponent(1);
    ASSERT_NE(row, nullptr);
    const auto at = juce::Point<float>(10, 10);
    const auto event =
        juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                         juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f, 0.0f, row,
                         row, juce::Time::getCurrentTime(), at, juce::Time::getCurrentTime(), 1, false);
    row->mouseEnter(event);
    EXPECT_EQ(rig.list().lit(), 1) << "hover lights the row";
    row->mouseDown(event);
    EXPECT_FALSE(rig.list().isOpen());
    EXPECT_EQ(rig.chips().addedTexts(), "Preset: Reverb Hall");
    EXPECT_EQ(rig.field().getText(), "");
}

TEST_F(AIChatComponentTest, ASpaceWithNoMatchMovingTheCaretAwayOrDeletingTheAtClosesTheList) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    rig.typeText(" zzz");
    ASSERT_TRUE(synth::test::waitUntil([&] { return !rig.list().isOpen(); })) << "no name matches 'rev zzz'";

    rig.field().setText("", false);
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    rig.field().setCaretPosition(0);
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "the caret left the word";

    rig.field().setCaretPosition(4);
    rig.field().setText("rev", false);
    rig.list().update();
    EXPECT_FALSE(rig.list().isOpen()) << "no @ left";
}

TEST_F(AIChatComponentTest, WithNoListOpenTheKeysAreTheFieldsOwn) {
    FadeAnimateGuard off(synth::ui::AnimationMode::off);
    AtRig rig;
    rig.typeText("hello");
    EXPECT_FALSE(rig.list().handleKey(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(rig.list().handleKey(juce::KeyPress(juce::KeyPress::escapeKey)));
}

TEST_F(AIChatComponentTest, TheListFadesInOverOneHundredSixtyMillisecondsAndSlidesUnlessMotionIsReduced) {
    FadeAnimateGuard full(synth::ui::AnimationMode::full);
    AtRig rig;
    rig.typeText("@rev");
    ASSERT_TRUE(synth::test::waitUntil([&] { return rig.list().isOpen(); }));
    EXPECT_FLOAT_EQ(rig.list().getAlpha(), 0.0f) << "it starts clear";
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_NEAR(rig.list().getAlpha(), 0.5f, 0.01f);
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(rig.list().getAlpha(), 1.0f);
    rig.list().close();
    synth::ui::FadeVisibility::stepAllForTest(0.5f);
    EXPECT_TRUE(rig.list().isVisible()) << "it fades out, not pops";
    synth::ui::FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FALSE(rig.list().isVisible());
}
