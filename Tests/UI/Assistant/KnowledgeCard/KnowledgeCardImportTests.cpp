// Concern: the Knowledge card's reasons and Import... -- the muted line under a note, the Imported badge, what the
// toast says and its Undo, where the view and the keyboard go, rows growing into an empty or scrolled list, and an
// import that answers after the card has closed.
#include "../../Layout/ExitEnterList/OneMovement.h"
#include "../AIChatComponent/AIChatComponentTestFixture.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeImport.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Layout/ReducedMotion.h"
#include <gtest/gtest.h>

using synth::KnowledgeStore;
using synth::knowledge::Note;
using synth::knowledge::Reach;
using synth::ui::KnowledgeCard;

namespace {

struct Rig {
    KnowledgeStore store;
    KnowledgeCard card{store};
    int undone = 0;
    Rig() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
        store.setUndo([this] { ++undone; });
        card.setSize(KnowledgeCard::kWidth, 420);
        card.setVisible(true);
    }
    ~Rig() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
    void drain() {
        for (int i = 0; i < 3; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
        card.finishGlidesForTest();
    }
    void moving() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
        synth::ui::setReducedMotionForTest(false);
        card.forceRowMotionForTest(true);
    }
    juce::String importOne(const juce::String& text, const juce::String& why) {
        Note note;
        note.text = text;
        note.why = why;
        const auto ids = store.importNotes({note}).addedIds;
        drain();
        return ids[0];
    }
    synth::ui::KnowledgeImportOutcome importText(const juce::String& json) {
        juce::TemporaryFile temp(".json");
        temp.getFile().replaceWithText(json);
        const auto outcome = synth::ui::importKnowledgeFile(store, temp.getFile());
        card.showImportOutcome(outcome);
        return outcome;
    }
};

const char* kTwo = R"([{"text": "Slow, dark pads", "why": "They open slowly"}, "No distortion"])";

juce::String listOf(int count, const juce::String& prefix = "note ") {
    juce::Array<juce::var> list;
    for (int i = 0; i < count; ++i)
        list.add(prefix + juce::String(i));
    return juce::JSON::toString(juce::var(list));
}

} // namespace

TEST(KnowledgeCardReason, ShowsUnderTheNoteAndOnlyWhenThereIsOne) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto plain = rig.store.addNote("Mine", Reach::Everywhere);
    const auto id = rig.importOne("Slow, dark pads", "They open slowly");
    auto* row = rig.card.rowForIdForTest(id);
    ASSERT_NE(row, nullptr);
    const auto& why = row->whyLabelForTest();
    EXPECT_EQ(why.getText(), "They open slowly");
    EXPECT_GE(why.getY(), row->textLabelForTest().getBottom());
    EXPECT_GT(why.getHeight(), 0);
    EXPECT_EQ(row->sourceBadgeKindForTest(), synth::ui::BadgeKind::Imported);
    EXPECT_TRUE(row->getTitle().contains("imported")) << row->getTitle();
    EXPECT_TRUE(row->getDescription().contains("They open slowly")) << row->getDescription();
    auto* mine = rig.card.rowForIdForTest(plain);
    EXPECT_EQ(mine->whyLabelForTest().getHeight(), 0);
    EXPECT_EQ(mine->getHeight(), synth::ui::KnowledgeCardRow::kHeight);
    EXPECT_GT(row->getHeight(), mine->getHeight());
}

TEST(KnowledgeCardReason, ALongReasonStopsAtTwoLinesAndTheTooltipHoldsAllOfIt) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto shortId = rig.importOne("a", "one line");
    const auto words = juce::String::repeatedString("steady kick ", 16).trim();
    const auto longId = rig.importOne("b", words);
    auto* one = rig.card.rowForIdForTest(shortId);
    auto* two = rig.card.rowForIdForTest(longId);
    EXPECT_GT(two->whyLabelForTest().getHeight(), one->whyLabelForTest().getHeight());
    EXPECT_LE(two->whyLabelForTest().getHeight(), 2 * one->whyLabelForTest().getHeight());
    EXPECT_EQ(two->getTooltip(), words);
    EXPECT_TRUE(one->getTooltip().isEmpty());
}

TEST(KnowledgeCardReason, EditingAnImportedNoteTakesTheReasonAway) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.importOne("Slow, dark pads", "They open slowly");
    auto* row = rig.card.rowForIdForTest(id);
    row->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    row->editorForTest().setText("Slow, bright pads", false);
    row->editorForTest().keyPressed(juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier, 0));
    rig.drain();
    row = rig.card.rowForIdForTest(id);
    EXPECT_TRUE(row->whyLabelForTest().getText().isEmpty());
    EXPECT_EQ(row->sourceBadgeKindForTest(), synth::ui::BadgeKind::FromYou);
    EXPECT_EQ(row->getHeight(), synth::ui::KnowledgeCardRow::kHeight);
}

TEST(KnowledgeCardImport, TheButtonAsksTheOpenerAndExplainsItself) {
    juce::MessageManager::getInstance();
    Rig rig;
    int asked = 0;
    rig.card.onImport = [&] { ++asked; };
    auto& button = rig.card.importButtonForTest();
    EXPECT_EQ(button.getTitle(), "Import notes");
    EXPECT_TRUE(button.getTooltip().contains("file"));
    EXPECT_LE(button.getTooltip().length(), 90);
    EXPECT_TRUE(button.getWantsKeyboardFocus());
    EXPECT_FALSE(button.getBounds().intersects(rig.card.searchForTest().getBounds()));
    EXPECT_EQ(rig.card.getComponentAt(button.getBounds().getCentre()), &button);
    button.triggerClick();
    rig.drain();
    EXPECT_EQ(asked, 1);
}

TEST(KnowledgeCardImport, SaysWhatCameInAndUndoIsTheAppsUndo) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.store.addNote("No distortion", Reach::Everywhere);
    rig.drain();
    rig.card.searchForTest().setText("zzz");
    const auto outcome = rig.importText(kTwo);
    EXPECT_EQ(outcome.message, "Added 1 note, skipped 1 you have");
    EXPECT_FALSE(outcome.warning);
    EXPECT_EQ(rig.card.toastForTest().getMessageForTest(), outcome.message);
    EXPECT_TRUE(rig.card.toastForTest().isVisible());
    EXPECT_TRUE(rig.card.searchForTest().getText().isEmpty()) << "a search never hides what just came in";
    EXPECT_NE(rig.card.rowForIdForTest(outcome.addedIds[0]), nullptr);
    juce::Button* undo = nullptr;
    for (auto* child : rig.card.toastForTest().getChildren())
        if (auto* b = dynamic_cast<juce::Button*>(child); b != nullptr && b->getButtonText() == "Undo")
            undo = b;
    ASSERT_NE(undo, nullptr);
    undo->onClick();
    EXPECT_EQ(rig.undone, 1);
}

TEST(KnowledgeCardImport, EveryOutcomeHasItsOwnWords) {
    juce::MessageManager::getInstance();
    Rig rig;
    EXPECT_EQ(rig.importText("nope").message, "That file isn't a list of notes");
    EXPECT_EQ(rig.card.toastForTest().getSeverityForTest(), synth::ui::ToastComponent::Severity::warning);
    EXPECT_TRUE(rig.store.notes().empty());
    EXPECT_EQ(rig.importText(kTwo).message, "Added 2 notes");
    EXPECT_EQ(rig.importText(kTwo).message, "You already have all 2 notes");
    EXPECT_EQ(rig.importText("[\"No distortion\"]").message, "You already have that note");
    EXPECT_EQ(rig.importText("[\"new\", \"\", 3]").message, "Added 1 note, 2 had no words");
    EXPECT_EQ(rig.importText("[\"newer\", \"\", \"new\"]").message, "Added 1, skipped 1, empty 1");
    const auto full = rig.importText(listOf(KnowledgeStore::kMaxGlobalNotes));
    EXPECT_TRUE(full.message.contains("no room for 4")) << full.message;
    EXPECT_EQ(rig.importText("[\"one more\"]").message, "Your list is full (200 notes)");
}

TEST(KnowledgeCardImport, ANewNoteOutOfViewIsGlidedTo) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.importText(listOf(20));
    rig.card.listViewportForTest().setViewPosition(0, 0);
    rig.moving();
    rig.card.scrollFlyForTest().setAnimateOffScreenForTest(true);
    const auto outcome = rig.importText(R"(["the last one"])");
    auto& view = rig.card.listViewportForTest();
    EXPECT_EQ(view.getViewPositionY(), 0) << "it starts from where the list stood";
    rig.card.scrollFlyForTest().stepForTest(100.0);
    const int midway = view.getViewPositionY();
    EXPECT_GT(midway, 0);
    rig.card.scrollFlyForTest().stepForTest(1000.0);
    EXPECT_GT(view.getViewPositionY(), midway);
    auto* row = rig.card.rowForIdForTest(outcome.addedIds[0]);
    ASSERT_NE(row, nullptr);
    EXPECT_TRUE(view.getViewArea().contains(row->getBounds()));
    EXPECT_EQ(rig.card.activeRowIdForTest(), row->noteId());
}

// Notes arriving in an empty list grow in like any other, and undo and redo of the set move too.
TEST(KnowledgeCardImport, NotesGrowIntoAnEmptyListAndUndoShrinksThemAway) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.moving();
    const auto id = rig.store.addNote("First", Reach::Everywhere);
    ASSERT_NE(rig.card.rowMotionForTest(), nullptr);
    synth::test::expectRowMovesWithItsSpace(*rig.card.rowMotionForTest(), id, false);
    rig.card.rowMotionForTest()->finishNow();
    const auto added = rig.store.state();
    rig.store.restoreState({});
    synth::test::expectRowMovesWithItsSpace(*rig.card.rowMotionForTest(), id, true);
    rig.card.rowMotionForTest()->finishNow();
    EXPECT_TRUE(rig.card.emptyMessageShownForTest());
    rig.store.restoreState(added);
    synth::test::expectRowMovesWithItsSpace(*rig.card.rowMotionForTest(), id, false);
}

TEST(KnowledgeCardImport, AScrolledListMovesItsRowsFromWhereTheyStand) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.importText(listOf(20));
    auto& view = rig.card.listViewportForTest();
    view.setViewPosition(0, 300);
    rig.moving();
    int shown = -1;
    for (int i = 0; i < rig.card.rowCountForTest() && shown < 0; ++i)
        if (rig.card.rowForTest(i)->getY() >= 300)
            shown = i;
    ASSERT_GE(shown, 0);
    const auto stays = rig.card.rowForTest(shown)->noteId();
    const float expected = (float)(view.getY() + rig.card.rowForTest(shown)->getY() - 300);
    rig.store.removeNote(rig.card.rowForTest(shown + 1)->noteId());
    ASSERT_NE(rig.card.rowMotionForTest(), nullptr);
    ASSERT_TRUE(rig.card.rowMotionForTest()->isRunning());
    const auto drawn = rig.card.rowMotionForTest()->drawnRectFor(stays);
    ASSERT_TRUE(drawn.has_value());
    EXPECT_NEAR(drawn->getY(), expected, 0.5f);
}

// The file dialog can outlive the card (a click elsewhere closes the card): the notes still land and the card comes
// back to say so.
TEST_F(AIChatComponentTest, AnImportThatAnswersAfterTheCardClosedStillLandsAndReopensTheCard) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    synth::AIChatComponent chat(service);
    chat.setSize(420, 600);
    chat.getKnowledgeStore().restoreState({});

    std::unique_ptr<juce::Component> open;
    int opened = 0;
    synth::ui::test_hooks::popoverLauncherForTest() = [&](std::unique_ptr<juce::Component> c, juce::Rectangle<int>) {
        ++opened;
        open = std::move(c);
        return nullptr;
    };
    std::function<void(const juce::File&)> answer;
    synth::ui::knowledgeImportSeams().prompt = [&](std::function<void(const juce::File&)> onFile) { answer = onFile; };

    chat.getKnowledgeButtonForTesting().onClick();
    auto* card = dynamic_cast<KnowledgeCard*>(open.get());
    ASSERT_NE(card, nullptr);
    card->importButtonForTest().onClick();
    ASSERT_TRUE(answer != nullptr);
    open.reset();

    answer(juce::File{}); // a cancel
    EXPECT_TRUE(chat.getKnowledgeStore().notes().empty());
    EXPECT_EQ(opened, 1);

    juce::TemporaryFile temp(".json");
    temp.getFile().replaceWithText(kTwo);
    answer(temp.getFile());
    EXPECT_EQ(chat.getKnowledgeStore().notes().size(), 2u);
    EXPECT_EQ(opened, 2);
    card = dynamic_cast<KnowledgeCard*>(open.get());
    ASSERT_NE(card, nullptr);
    EXPECT_EQ(card->toastForTest().getMessageForTest(), "Added 2 notes");

    open.reset();
    chat.getKnowledgeStore().restoreState({});
    synth::ui::knowledgeImportSeams() = {};
    synth::ui::test_hooks::popoverLauncherForTest() = nullptr;
}
