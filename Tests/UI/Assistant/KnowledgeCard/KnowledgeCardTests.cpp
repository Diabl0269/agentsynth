// Concern: the Knowledge card -- its words, its rows and their switches, the keys (Up/Down, Space, Enter, Delete, Esc),
// editing, the live last line, the master switch, and that every control can be reached by a click that lands on it.
#include "../../Layout/ExitEnterList/OneMovement.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/Layout/ReducedMotion.h"
#include <gtest/gtest.h>

using synth::KnowledgeStore;
using synth::knowledge::Reach;
using synth::knowledge::Source;
using synth::ui::KnowledgeCard;

namespace {

struct Rig {
    KnowledgeStore store;
    KnowledgeCard card{store};
    Rig() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
        card.setSize(KnowledgeCard::kWidth, 420);
        card.setVisible(true);
    }
    ~Rig() { synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem); }

    void drain() {
        for (int i = 0; i < 3; ++i)
            juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    }
    juce::String addNote(const juce::String& text, Reach reach = Reach::Everywhere) {
        const auto id = store.addNote(text, reach);
        drain();
        return id;
    }
    bool press(juce::Component& c, int code, int mods = 0) { return c.keyPressed(juce::KeyPress(code, mods, 0)); }
};

} // namespace

TEST(KnowledgeCard, ShowsItsTitleSubtitleAndAnEmptyListMessage) {
    juce::MessageManager::getInstance();
    Rig rig;
    EXPECT_EQ(rig.card.titleTextForTest(), "Knowledge");
    EXPECT_EQ(rig.card.subtitleTextForTest(),
              "Short notes the assistant reads with each request. Only you see and edit them.");
    EXPECT_EQ(rig.card.rowCountForTest(), 0);
    EXPECT_TRUE(rig.card.emptyMessageShownForTest());
    EXPECT_TRUE(rig.card.growsFromOpener());
}

TEST(KnowledgeCard, TheAddFieldAndButtonAddANoteWithTheChosenReach) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.card.addFieldForTest().setText("Slow, dark pads", true);
    rig.card.addButtonForTest().triggerClick();
    rig.drain();
    ASSERT_EQ(rig.store.notes().size(), 1u);
    EXPECT_EQ(rig.store.notes()[0].text, "Slow, dark pads");
    EXPECT_EQ(rig.store.notes()[0].reach, Reach::Everywhere);
    EXPECT_EQ(rig.card.rowCountForTest(), 1);
    EXPECT_TRUE(rig.card.addFieldForTest().isEmpty());

    rig.card.reachChipForTest().triggerClick();
    rig.card.addFieldForTest().setText("This song only", true);
    rig.card.addButtonForTest().triggerClick();
    rig.drain();
    ASSERT_EQ(rig.store.notes().size(), 2u);
    EXPECT_EQ(rig.store.notes()[1].reach, Reach::ThisSong);
}

TEST(KnowledgeCard, AnEmptyFieldAddsNothing) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.card.addButtonForTest().triggerClick();
    rig.drain();
    EXPECT_TRUE(rig.store.notes().empty());
}

TEST(KnowledgeCard, TheRowSwitchTurnsANoteOffAndDimsItsRow) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("Slow, dark pads");
    auto* row = rig.card.rowForIdForTest(id);
    ASSERT_NE(row, nullptr);
    EXPECT_FALSE(row->isDimmedForTest());
    row->switchForTest().triggerClick();
    rig.drain();
    EXPECT_FALSE(rig.store.find(id)->enabled);
    EXPECT_TRUE(rig.card.rowForIdForTest(id)->isDimmedForTest());
}

TEST(KnowledgeCard, RowBadgesSayWhereTheNoteReachesAndWhereItCameFrom) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto a = rig.addNote("everywhere");
    const auto b = rig.addNote("here", Reach::ThisSong);
    EXPECT_EQ(rig.card.rowForIdForTest(a)->reachBadgeKindForTest(), synth::ui::BadgeKind::Everywhere);
    EXPECT_EQ(rig.card.rowForIdForTest(b)->reachBadgeKindForTest(), synth::ui::BadgeKind::ThisSong);
    EXPECT_EQ(rig.card.rowForIdForTest(a)->sourceBadgeKindForTest(), synth::ui::BadgeKind::FromYou);

    auto state = rig.store.state();
    state.notes[0].source = Source::Learned;
    rig.store.restoreState(state);
    rig.drain();
    EXPECT_EQ(rig.card.rowForIdForTest(a)->sourceBadgeKindForTest(), synth::ui::BadgeKind::Learned);
}

TEST(KnowledgeCard, TheLastLineCountsTheNotesAndWordsSentAndFollowsEveryChange) {
    juce::MessageManager::getInstance();
    Rig rig;
    EXPECT_TRUE(rig.card.summaryTextForTest().contains("no notes"));
    const auto id = rig.addNote("Slow, dark pads");
    EXPECT_EQ(rig.card.summaryTextForTest(),
              "Sent with each request: the 1 note switched on that applies to this song, about 3 words. Nothing else "
              "leaves your computer.");
    rig.store.setNoteEnabled(id, false);
    EXPECT_TRUE(rig.card.summaryTextForTest().contains("no notes"));
    rig.store.setNoteEnabled(id, true);
    rig.store.setMasterOn(false);
    EXPECT_TRUE(rig.card.summaryTextForTest().contains("no notes"));
}

TEST(KnowledgeCard, TheMasterSwitchTurnsKnowledgeOffForEverySong) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.addNote("a note");
    EXPECT_TRUE(rig.card.masterSwitchForTest().getToggleState());
    rig.card.masterSwitchForTest().triggerClick();
    rig.drain();
    EXPECT_FALSE(rig.store.masterOn());
    EXPECT_TRUE(rig.store.linesToSend().isEmpty());
    EXPECT_EQ(rig.card.rowCountForTest(), 1) << "the list stays";
}

TEST(KnowledgeCard, SpaceFlipsTheFocusedRowsSwitchAndDeleteRemovesTheRow) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("one");
    auto* row = rig.card.rowForIdForTest(id);
    ASSERT_NE(row, nullptr);
    EXPECT_TRUE(rig.press(*row, juce::KeyPress::spaceKey));
    rig.drain();
    EXPECT_FALSE(rig.store.find(id)->enabled);

    EXPECT_TRUE(rig.press(*rig.card.rowForIdForTest(id), juce::KeyPress::deleteKey));
    rig.drain();
    EXPECT_EQ(rig.store.find(id), nullptr);
    EXPECT_EQ(rig.card.rowCountForTest(), 0);
}

TEST(KnowledgeCard, UpAndDownWalkTheRowsAndStopAtTheEnds) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto a = rig.addNote("a");
    const auto b = rig.addNote("b");
    auto* rowA = rig.card.rowForIdForTest(a);
    rowA->grabKeyboardFocus();
    rig.press(*rowA, juce::KeyPress::downKey);
    EXPECT_EQ(rig.card.activeRowIdForTest(), b);
    rig.press(*rig.card.rowForIdForTest(b), juce::KeyPress::downKey);
    EXPECT_EQ(rig.card.activeRowIdForTest(), b) << "no wrap past the last row";
    rig.press(*rig.card.rowForIdForTest(b), juce::KeyPress::upKey);
    EXPECT_EQ(rig.card.activeRowIdForTest(), a);
}

TEST(KnowledgeCard, EnterEditsAndCmdEnterSavesWhileEscapeKeepsTheOldText) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("old text");
    auto* row = rig.card.rowForIdForTest(id);
    EXPECT_TRUE(rig.press(*row, juce::KeyPress::returnKey));
    ASSERT_TRUE(row->isEditorShownForTest());
    row->editorForTest().setText("new text", false);
    EXPECT_TRUE(rig.press(row->editorForTest(), juce::KeyPress::escapeKey));
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "old text");
    EXPECT_FALSE(row->isEditorShownForTest());

    rig.press(*row, juce::KeyPress::returnKey);
    row->editorForTest().setText("new text", false);
    EXPECT_TRUE(rig.press(row->editorForTest(), juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier));
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "new text");
    EXPECT_EQ(rig.store.find(id)->source, Source::FromYou);
}

TEST(KnowledgeCard, TheSearchFieldNarrowsTheRowsAndAMissShowsTheEmptyMessage) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.addNote("warm pads");
    rig.addNote("short drums");
    rig.card.searchForTest().setText("drum");
    rig.drain();
    EXPECT_EQ(rig.card.rowCountForTest(), 1);
    rig.card.searchForTest().setText("zzz");
    rig.drain();
    EXPECT_EQ(rig.card.rowCountForTest(), 0);
    EXPECT_TRUE(rig.card.emptyMessageShownForTest());
}

TEST(KnowledgeCard, EveryControlIsNamedForAScreenReaderAndHasAShortTooltip) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("a note");
    auto* row = rig.card.rowForIdForTest(id);
    for (juce::Component* c : std::initializer_list<juce::Component*>{
             &rig.card.masterSwitchForTest(), &rig.card.addFieldForTest(), &rig.card.addButtonForTest(),
             &rig.card.reachChipForTest(), &row->switchForTest(), &row->editButtonForTest(),
             &row->deleteButtonForTest(), row}) {
        EXPECT_FALSE(c->getTitle().isEmpty()) << c->getComponentID();
        if (auto* client = dynamic_cast<juce::SettableTooltipClient*>(c))
            EXPECT_LE(client->getTooltip().length(), 90) << c->getComponentID();
    }
}

// A click lands on the control it is aimed at: nothing (the dimming overlay, the fade layers) covers a row's buttons.
TEST(KnowledgeCard, ARowsButtonsAreTheTopmostComponentAtTheirCentres) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("a note");
    rig.store.setNoteEnabled(id, false); // a dimmed row is the case an overlay could break
    rig.drain();
    auto* row = rig.card.rowForIdForTest(id);
    for (juce::Button* button :
         {static_cast<juce::Button*>(&row->switchForTest()), &row->editButtonForTest(), &row->deleteButtonForTest()}) {
        const auto centre = rig.card.getLocalPoint(button, button->getLocalBounds().getCentre());
        EXPECT_EQ(rig.card.getComponentAt(centre), button) << button->getComponentID();
    }
}

// A note added to the list grows with the space it takes; removing it still shrinks it first, then closes the gap.
TEST(KnowledgeCard, AnAddedNoteGrowsWithItsSpaceAndARemovedOneStillShrinksFirst) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.addNote("First");
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
    synth::ui::setReducedMotionForTest(false);
    rig.card.forceRowMotionForTest(true);

    const auto id = rig.store.addNote("Second", Reach::Everywhere);
    ASSERT_NE(rig.card.rowMotionForTest(), nullptr);
    synth::test::expectRowMovesWithItsSpace(*rig.card.rowMotionForTest(), id, false);
    rig.card.rowMotionForTest()->finishNow();

    // What the app's undo and redo of that add do.
    const auto added = rig.store.state();
    auto without = added;
    without.notes.pop_back();
    rig.store.restoreState(without);
    synth::test::expectRowMovesWithItsSpace(*rig.card.rowMotionForTest(), id, true);
    rig.card.rowMotionForTest()->finishNow();
    rig.store.restoreState(added);
    synth::test::expectRowMovesWithItsSpace(*rig.card.rowMotionForTest(), id, false);
    rig.card.rowMotionForTest()->finishNow();

    rig.store.removeNote(id);
    ASSERT_TRUE(rig.card.rowMotionForTest()->isRunning());
    EXPECT_FALSE(rig.card.rowMotionForTest()->timeline().together);
    EXPECT_TRUE(rig.card.rowMotionForTest()->timeline().hasExit);
    synth::ui::setReducedMotionForTest(std::nullopt);
}
