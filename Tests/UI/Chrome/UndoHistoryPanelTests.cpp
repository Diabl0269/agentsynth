// UndoHistoryPanelTests.cpp -- the Undo History panel (docs/layout/undo-history.md): its rows (newest on top, undone
// steps dimmed, the current one ticked, Start at the bottom), the jump a pick makes, and its keyboard path (Up, Down,
// Return, Escape) through the list's search field.
#include "../Layout/MotionPolish/MotionStep.h"
#include "../Layout/NativeWindowTestGuard.h"
#include "AppUndoManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Chrome/UndoHistory/UndoHistoryPanel.h"
#include "UI/Chrome/UndoHistory/UndoHistoryRows.h"
#include <gtest/gtest.h>

using synth::ui::UndoHistoryPanel;
namespace rows = synth::undo_history;

namespace {

struct PanelRig {
    AppUndoManager undo;
    synth::TimelineDoc doc;
    juce::Component parent;
    std::unique_ptr<UndoHistoryPanel> panel;
    int closes = 0, jumps = 0;

    // Five named steps: Add track, Rename track, Mute track, Solo track, Change track colour (oldest first).
    PanelRig() {
        synth::TrackId track;
        undo.recordTimelineChange(doc, [&] { track = doc.addTrack(synth::TrackKind::Midi, "Bass"); });
        undo.recordTimelineChange(doc, [&] { doc.setTrackName(track, "Lead"); });
        undo.recordTimelineChange(doc, [&] { doc.setTrackMuted(track, true); });
        undo.recordTimelineChange(doc, [&] { doc.setTrackSoloed(track, true); });
        undo.recordTimelineChange(doc, [&] { doc.setTrackColour(track, 0xff336699); });
        panel = std::make_unique<UndoHistoryPanel>(undo);
        panel->onCloseRequested = [this] { ++closes; };
        panel->onJumped = [this] { ++jumps; };
        parent.setSize(400, 600);
        parent.addAndMakeVisible(*panel);
        panel->setBounds(0, 0, UndoHistoryPanel::kWidth, 560);
        panel->refresh();
    }
    juce::String trackName() const { return doc.getTracks().front().name; }
};

} // namespace

TEST(UndoHistoryRows, NewestOnTopUndoneDimmedCurrentTickedAndStartLast) {
    AppUndoManager::History history;
    history.done = {{1, "Add track", "Bass"}, {2, "Rename track", "Lead"}, {3, "Mute track", "Lead"}};
    history.undone = {{4, "Solo track", "Lead"}, {5, "Change track colour", "Lead"}}; // next redo first
    const auto list = rows::rowsFor(history);
    ASSERT_EQ(list.size(), 6u);
    EXPECT_EQ(list[0].id, 5);
    EXPECT_EQ(list[1].id, 4);
    EXPECT_EQ(list[2].id, 3);
    EXPECT_EQ(list[5].id, rows::kStartId);
    EXPECT_TRUE(list[0].undone && list[1].undone);
    EXPECT_FALSE(list[2].undone);
    EXPECT_TRUE(list[2].current);
    EXPECT_EQ(rows::stepsTo(history, 5), 2) << "a dimmed row redoes up to it";
    EXPECT_EQ(rows::stepsTo(history, 3), 0) << "the current row goes nowhere";
    EXPECT_EQ(rows::stepsTo(history, 1), -2) << "an older row undoes the steps above it";
    EXPECT_EQ(rows::stepsTo(history, rows::kStartId), -3) << "Start undoes every step";
    EXPECT_EQ(rows::stepsTo(history, 99), 0) << "an id not listed does nothing";
}

TEST(UndoHistoryRows, AnEmptyHistoryIsTheStartRowAloneAndItIsCurrent) {
    const auto list = rows::rowsFor({});
    ASSERT_EQ(list.size(), 1u);
    EXPECT_TRUE(list[0].current);
    EXPECT_EQ(list[0].text, "Start");
}

TEST(UndoHistoryPanel, ListsTheStepsNewestFirstWithTheCurrentOneTicked) {
    PanelRig rig;
    const auto texts = rig.panel->getRowTextsForTest();
    ASSERT_EQ(texts.size(), 6u);
    EXPECT_EQ(texts[0], "Change track colour");
    EXPECT_EQ(texts[1], "Solo track");
    EXPECT_EQ(texts[4], "Add track");
    EXPECT_EQ(texts[5], "Start");
    EXPECT_TRUE(rig.panel->isRowTickedForTest(0));
    EXPECT_EQ(rig.panel->getHighlightedRowForTest(), 0) << "the keys start on the current step";
}

TEST(UndoHistoryPanel, ClickingTheThirdRowUndoesTwoStepsAndDimsTheRowsAboveIt) {
    FadeAnimateGuard guard;
    PanelRig rig;
    rig.panel->chooseRowForTest(2);
    EXPECT_EQ(rig.jumps, 1);
    EXPECT_EQ(rig.undo.getHistory().undone.size(), 2u);
    EXPECT_TRUE(rig.panel->isRowTickedForTest(2));
    EXPECT_FALSE(rig.panel->isRowTickedForTest(0));
    EXPECT_EQ(rig.panel->getRowTextsForTest().size(), 6u) << "the undone steps stay listed";
    stepMotion(1.0f);
    EXPECT_FLOAT_EQ(rig.panel->getRowDimAmountForTest(0), 1.0f);
    EXPECT_FLOAT_EQ(rig.panel->getRowDimAmountForTest(1), 1.0f);
    EXPECT_FLOAT_EQ(rig.panel->getRowDimAmountForTest(2), 0.0f);

    rig.panel->chooseRowForTest(0); // a dimmed row is still a pick: it redoes up to it
    EXPECT_TRUE(rig.undo.getHistory().undone.empty());
    EXPECT_TRUE(rig.panel->isRowTickedForTest(0));
}

TEST(UndoHistoryPanel, ArrowsMoveTheHighlightReturnJumpsAndEscapeAsksToClose) {
    PanelRig rig;
    EXPECT_TRUE(rig.panel->sendKeyForTest(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_TRUE(rig.panel->sendKeyForTest(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_TRUE(rig.panel->sendKeyForTest(juce::KeyPress(juce::KeyPress::upKey)));
    EXPECT_EQ(rig.panel->getHighlightedRowForTest(), 1);
    EXPECT_TRUE(rig.panel->sendKeyForTest(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(rig.undo.getHistory().undone.size(), 1u) << "Return jumps to the highlighted step";
    EXPECT_EQ(rig.trackName(), "Lead");
    EXPECT_EQ(rig.closes, 0) << "a pick keeps the panel open";
    EXPECT_EQ(rig.panel->getHighlightedRowForTest(), 1) << "the highlight stays on the picked row";

    EXPECT_TRUE(rig.panel->sendKeyForTest(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_EQ(rig.closes, 1);
}

TEST(UndoHistoryPanel, ANewEditAfterAJumpDropsTheDimmedRows) {
    FadeAnimateGuard guard;
    PanelRig rig;
    rig.panel->chooseRowForTest(2);
    rig.undo.recordTimelineChange(rig.doc, [&] { rig.doc.setTrackArmed(rig.doc.getTracks().front().id, true); });
    rig.panel->refresh();
    stepMotion(1.0f);
    rig.panel->refresh(); // the rows that faded out are gone once the next rebuild runs
    const auto texts = rig.panel->getRowTextsForTest();
    ASSERT_EQ(texts.size(), 5u);
    EXPECT_EQ(texts[0], "Arm track");
    EXPECT_TRUE(rig.panel->isRowTickedForTest(0));
}

TEST(UndoHistoryPanel, ThePanelAndItsCloseButtonAreNamedForScreenReaders) {
    PanelRig rig;
    EXPECT_EQ(rig.panel->getTitle(), "Undo History");
    EXPECT_TRUE(rig.panel->getCloseButton().getTitle().isNotEmpty());
    rig.panel->setShortcutText("Opt+Cmd+Z");
    EXPECT_TRUE(rig.panel->getCloseButton().getTooltip().contains("Opt+Cmd+Z"));
}

// Docked, the list draws no card inside the panel: beside the search field's focus margin the panel ground shows,
// with the field right under the title and one divider before the rows.
TEST(UndoHistoryPanel, TheListIsFlatUnderTheTitleWithOneDivider) {
    PanelRig rig;
    juce::Image image(juce::Image::ARGB, rig.panel->getWidth(), rig.panel->getHeight(), true,
                      juce::SoftwareImageType());
    juce::Graphics g(image);
    rig.panel->paintEntireComponent(g, false);
    const int below = rig.panel->getHeight() - 20; // under the last row
    const auto ground = image.getPixelAt(2, below);
    EXPECT_EQ(image.getPixelAt(6, below), ground) << "no card border inside the panel";
    EXPECT_EQ(image.getPixelAt(20, below), ground) << "no card fill inside the panel";
    EXPECT_EQ(image.getPixelAt(7, 53), ground) << "the search field has no box of its own";
    int dividers = 0;
    for (int y = 66; y < 73; ++y) // between the search field and the first row
        dividers += image.getPixelAt(7, y) != ground ? 1 : 0;
    EXPECT_EQ(dividers, 1);
}

// Closing the window while the list's search field holds the keys: the panel goes away without handing focus back to
// a list it has already destroyed (it crashed on quit once).
TEST(UndoHistoryPanel, IsDestroyedSafelyWhileItsListHoldsTheKeys) {
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    PanelRig rig;
    rig.parent.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    rig.parent.setVisible(true);
    rig.panel->focusList();
    if (!rig.panel->hasKeyboardFocus(true))
        GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    rig.panel.reset();
    EXPECT_EQ(rig.parent.getNumChildComponents(), 0);
    rig.parent.removeFromDesktop();
}
