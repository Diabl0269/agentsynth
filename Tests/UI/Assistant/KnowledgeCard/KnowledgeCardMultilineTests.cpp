// Concern: multi-line notes in the Knowledge card -- the one key rule in the row editor and the Add field (Cmd+Enter
// saves, Enter is a new line, Esc keeps the old text, Tab leaves), the editor growing to four lines, the row showing
// three lines, the 120 cap with its counter, and what a request carries (one entry per note).
#include "../../../TestWait.h"
#include "UI/Assistant/KnowledgeCard/KnowledgeCard.h"
#include "UI/Layout/ReducedMotion.h"
#include <gtest/gtest.h>

using synth::KnowledgeStore;
using synth::knowledge::Reach;
using synth::ui::KnowledgeCard;
using synth::ui::NoteTextEditor;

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
        card.finishGlidesForTest();
    }
    juce::String addNote(const juce::String& text) {
        const auto id = store.addNote(text, Reach::Everywhere);
        drain();
        return id;
    }
    static bool press(juce::Component& c, int code, int mods = 0) {
        return c.keyPressed(juce::KeyPress(code, mods, 0));
    }
    static bool cmdEnter(juce::Component& c) {
        return press(c, juce::KeyPress::returnKey, juce::ModifierKeys::commandModifier);
    }
};

// What typing does: each character through the editor's own key path, a Return as the key.
void typeInto(NoteTextEditor& editor, const juce::String& text) {
    for (auto ch : text) {
        if (ch == '\n')
            editor.keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
        else
            editor.insertTextAtCaret(juce::String::charToString(ch));
    }
}

} // namespace

TEST(KnowledgeCardMultiline, EnterInTheRowEditorIsANewLineAndCmdEnterSavesBothLines) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("first");
    auto* row = rig.card.rowForIdForTest(id);
    Rig::press(*row, juce::KeyPress::returnKey);
    ASSERT_TRUE(row->isEditorShownForTest());
    auto& editor = row->editorForTest();
    editor.setText("", false);
    typeInto(editor, "Slow pads\nwith a long tail");
    EXPECT_EQ(editor.getText(), "Slow pads\nwith a long tail");
    EXPECT_TRUE(row->isEditorShownForTest()) << "Enter did not save";
    EXPECT_EQ(rig.store.find(id)->text, "first");
    EXPECT_TRUE(Rig::cmdEnter(editor));
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "Slow pads\nwith a long tail");
    EXPECT_FALSE(row->isEditorShownForTest());
    EXPECT_EQ(row->textLabelForTest().getText(), "Slow pads\nwith a long tail");
    // A request still carries one entry for the note, the newline a space.
    ASSERT_EQ(rig.store.linesToSend().size(), 1);
    EXPECT_EQ(rig.store.linesToSend()[0], "Slow pads with a long tail");
}

TEST(KnowledgeCardMultiline, ControlEnterSavesToo) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("old");
    auto* row = rig.card.rowForIdForTest(id);
    Rig::press(*row, juce::KeyPress::returnKey);
    row->editorForTest().setText("new\nlines", false);
    EXPECT_TRUE(Rig::press(row->editorForTest(), juce::KeyPress::returnKey, juce::ModifierKeys::ctrlModifier));
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "new\nlines");
}

TEST(KnowledgeCardMultiline, EscapeKeepsTheOldTextAndTabMovesFocusOutWithoutATab) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("old\ntext");
    auto* row = rig.card.rowForIdForTest(id);
    Rig::press(*row, juce::KeyPress::returnKey);
    auto& editor = row->editorForTest();
    EXPECT_EQ(editor.getText(), "old\ntext") << "the editor opens on the whole note";
    typeInto(editor, " more");
    EXPECT_FALSE(Rig::press(editor, juce::KeyPress::tabKey)) << "Tab is left for the focus traverser";
    EXPECT_FALSE(editor.getText().contains("\t"));
    EXPECT_TRUE(Rig::press(editor, juce::KeyPress::escapeKey));
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "old\ntext");
    EXPECT_FALSE(row->isEditorShownForTest());
}

TEST(KnowledgeCardMultiline, TheEditorGrowsToFourLinesThenScrollsAndTheRowFollows) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("one");
    auto* row = rig.card.rowForIdForTest(id);
    Rig::press(*row, juce::KeyPress::returnKey);
    rig.drain();
    auto& editor = row->editorForTest();
    const int oneLine = row->getHeight();
    const int editorOne = editor.getHeight();
    EXPECT_EQ(editorOne, NoteTextEditor::heightForLines(1));

    typeInto(editor, "\ntwo");
    rig.drain();
    EXPECT_EQ(editor.getHeight(), NoteTextEditor::heightForLines(2));
    EXPECT_EQ(row->getHeight(), oneLine + NoteTextEditor::heightForLines(2) - editorOne);

    typeInto(editor, "\nthree\nfour");
    rig.drain();
    EXPECT_EQ(editor.getHeight(), NoteTextEditor::heightForLines(4));
    const int fourLines = row->getHeight();

    typeInto(editor, "\nfive");
    rig.drain();
    EXPECT_EQ(editor.getHeight(), NoteTextEditor::heightForLines(4)) << "no more growth: it scrolls inside";
    EXPECT_EQ(row->getHeight(), fourLines);
    EXPECT_LE(editor.getHeight() + 8, row->getHeight());

    editor.setText("one", true);
    rig.drain();
    row->finishHeightForTest();
    rig.card.finishGlidesForTest();
    EXPECT_EQ(row->getHeight(), oneLine) << "and it shrinks back";
}

TEST(KnowledgeCardMultiline, TheRowHeightGlidesWhenEditOpensAndCloses) {
    juce::MessageManager::getInstance();
    synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
    KnowledgeStore store;
    KnowledgeCard card{store};
    card.setSize(KnowledgeCard::kWidth, 420);
    card.setVisible(true);
    const auto id = store.addNote("a note", Reach::Everywhere);
    ASSERT_TRUE(synth::test::waitUntil([&] { return card.rowForIdForTest(id) != nullptr; }));
    auto* row = card.rowForIdForTest(id);
    row->finishHeightForTest();
    const int resting = row->currentHeight();
    row->beginEdit();
    EXPECT_NE(row->targetHeight(), resting);
    row->finishHeightForTest();
    EXPECT_EQ(row->currentHeight(), row->targetHeight());
    synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
}

TEST(KnowledgeCardMultiline, TheRowShowsThreeLinesAndTheTooltipCarriesTheWholeNote) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("a\nb\nc\nd\ne");
    auto* row = rig.card.rowForIdForTest(id);
    EXPECT_EQ(row->displayLinesForTest(), 3);
    EXPECT_EQ(row->getTooltip(), "a\nb\nc\nd\ne");
    const auto shortId = rig.addNote("a\nb");
    auto* shortRow = rig.card.rowForIdForTest(shortId);
    EXPECT_EQ(shortRow->displayLinesForTest(), 2);
    EXPECT_TRUE(shortRow->getTooltip().isEmpty());
    EXPECT_GT(row->getHeight(), shortRow->getHeight());
}

TEST(KnowledgeCardMultiline, TheCapOf120HoldsAndTheCounterAppearsFrom100) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("note");
    auto* row = rig.card.rowForIdForTest(id);
    Rig::press(*row, juce::KeyPress::returnKey);
    auto& editor = row->editorForTest();
    editor.setText(juce::String::repeatedString("x", 99), true);
    rig.drain();
    EXPECT_FALSE(row->isCounterShownForTest());
    editor.setText(juce::String::repeatedString("x", 100), true);
    rig.drain();
    EXPECT_TRUE(row->isCounterShownForTest());
    EXPECT_EQ(row->counterLabelForTest().getText(), "100/120");
    editor.moveCaretToEnd();
    typeInto(editor, juce::String::repeatedString("y", 40));
    rig.drain();
    EXPECT_EQ(editor.getText().length(), 120) << "typing stops at the cap";
    EXPECT_EQ(row->counterLabelForTest().getText(), "120/120");
    editor.setText("short", true);
    rig.drain();
    EXPECT_FALSE(row->isCounterShownForTest());
}

TEST(KnowledgeCardMultiline, UndoAndRedoOfAnEditRestoreTheLines) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("one");
    synth::knowledge::State before = rig.store.state();
    synth::knowledge::State after;
    rig.store.setRecorder([&](const synth::knowledge::State& b, const synth::knowledge::State& a, bool) {
        before = b;
        after = a;
    });
    auto* row = rig.card.rowForIdForTest(id);
    Rig::press(*row, juce::KeyPress::returnKey);
    row->editorForTest().setText("one\ntwo", false);
    Rig::cmdEnter(row->editorForTest());
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "one\ntwo");
    rig.store.restoreState(before);
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "one");
    rig.store.restoreState(after);
    rig.drain();
    EXPECT_EQ(rig.store.find(id)->text, "one\ntwo");
}

TEST(KnowledgeCardMultiline, TheSummaryCountsWordsAcrossLines) {
    juce::MessageManager::getInstance();
    Rig rig;
    rig.addNote("one two\nthree four five");
    EXPECT_TRUE(rig.card.summaryTextForTest().contains("5 words")) << rig.card.summaryTextForTest();
}

TEST(KnowledgeCardMultiline, TheAddFieldFollowsTheSameKeysAndGrows) {
    juce::MessageManager::getInstance();
    Rig rig;
    auto& field = rig.card.addFieldForTest();
    const int rest = rig.card.addFieldHeightForTest();
    typeInto(field, "Dark pads\nlong tail");
    EXPECT_EQ(field.getText(), "Dark pads\nlong tail");
    rig.drain();
    EXPECT_GT(rig.card.addFieldHeightForTest(), rest) << "the field grows with its lines";
    EXPECT_TRUE(rig.store.notes().empty()) << "Enter only made a line";
    EXPECT_TRUE(Rig::cmdEnter(field));
    rig.drain();
    ASSERT_EQ(rig.store.notes().size(), 1u);
    EXPECT_EQ(rig.store.notes()[0].text, "Dark pads\nlong tail");
    EXPECT_TRUE(field.isEmpty());
    EXPECT_EQ(rig.card.addFieldHeightForTest(), rest);
}

TEST(KnowledgeCardMultiline, TheSaveHintNamesTheKeys) {
    EXPECT_TRUE(NoteTextEditor::saveHint().endsWith("to save, Esc to cancel")) << NoteTextEditor::saveHint();
}

TEST(KnowledgeCardMultiline, TabOrderInTheRowEditorIsFieldThenSaveThenReach) {
    juce::MessageManager::getInstance();
    Rig rig;
    const auto id = rig.addNote("note");
    auto* row = rig.card.rowForIdForTest(id);
    Rig::press(*row, juce::KeyPress::returnKey);
    rig.drain();
    EXPECT_LT(row->editorForTest().getExplicitFocusOrder(), row->saveButtonForTest().getExplicitFocusOrder());
    EXPECT_LT(row->saveButtonForTest().getExplicitFocusOrder(), row->reachChipForTest().getExplicitFocusOrder());
    EXPECT_TRUE(row->saveButtonForTest().isVisible());
    row->saveButtonForTest().triggerClick();
    rig.drain();
    EXPECT_FALSE(row->isEditorShownForTest());
}
