// The drum machine's selection and copying: Cmd-drag and Cmd-click and Shift+arrows select cells, Option-drag, paste
// and duplicate place copies as one undo step, Delete and Cut act on the selection, and the app's Cmd+C/V/D/X reach
// the grid. Everything is driven with real mouse and key events.

#include "../../App/FocusArbitration/FocusArbitrationTestFixture.h"
#include "../MultiSelectGestureRule.h"
#include "../PianoRoll/PianoRollTestHelpers.h"
#include "DrumDocFollower.h"
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

using synth::ui::DrumMachineComponent;

namespace {

constexpr int kPickKick = 36, kPickSnare = 38, kPickHat = 42;
const int kPickCmd = juce::ModifierKeys::commandModifier;
const int kPickAlt = juce::ModifierKeys::altModifier;
const int kPickShift = juce::ModifierKeys::shiftModifier;

struct DrumPickFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    DrumMachineComponent grid;
    ClipId clip;
    std::unique_ptr<drum_test::DocFollower> follower;

    explicit DrumPickFixture(double clipBeats = 4.0) {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        const auto track = doc.addTrack(TrackKind::Midi, "Drums");
        clip = doc.addClip(track, 0.0, clipBeats, "Beat 1");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 320);
        // Rows for the three drums used below, whatever the test adds later.
        add(kPickKick, 15);
        add(kPickSnare, 15);
        add(kPickHat, 15);
        grid.openClip(clip);
        follower = std::make_unique<drum_test::DocFollower>(doc, grid);
    }
    void add(int pitch, int step, int velocity = 100) {
        auto note = makeNote(step * 0.25, pitch, 0.25);
        note.velocity = velocity;
        doc.addNote(clip, note);
    }
    void settle() {
        grid.refreshFromDoc();
        undo.clearUndoHistory();
    }
    juce::Point<float> centre(int pitch, int step) {
        const int row = grid.rowOfPitch(pitch);
        EXPECT_GE(row, 0) << "pitch " << pitch << " has a row";
        return centreOf(grid.cellBounds(row, step));
    }
    void click(int pitch, int step, int mods = 0) {
        const auto p = centre(pitch, step);
        grid.mouseDown(leftClick(grid, p, mods));
        grid.mouseUp(leftClick(grid, p, mods));
    }
    void drag(int fromPitch, int fromStep, int toPitch, int toStep, int mods) {
        const auto from = centre(fromPitch, fromStep), to = centre(toPitch, toStep);
        grid.mouseDown(leftClick(grid, from, mods));
        grid.mouseDrag(leftDrag(grid, to, from, mods));
        grid.mouseUp(leftDrag(grid, to, from, mods));
    }
    bool press(int code, int mods = 0) { return grid.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }
    const synth::Clip& c() { return *doc.getClip(clip); }
    std::vector<int> stepsOf(int pitch) {
        std::vector<int> steps;
        for (const auto& note : c().notes)
            if (note.pitch == pitch && note.startBeat < 3.7) // step 15 holds the row keeper
                steps.push_back(static_cast<int>(std::floor(note.startBeat / 0.25 + 1.0e-6)));
        std::sort(steps.begin(), steps.end());
        return steps;
    }
    const synth::MidiNote* noteAt(int pitch, double beat) {
        for (const auto& note : c().notes)
            if (note.pitch == pitch && std::abs(note.startBeat - beat) < 1.0e-9)
                return &note;
        return nullptr;
    }
};

using PickedSteps = std::vector<int>;

} // namespace

TEST(DrumMachineSelectionTest, ACmdDraggedBoxSelectsEveryCellInItEmptyOnesIncluded) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.add(kPickHat, 1);
    f.settle();
    f.drag(kPickKick, 0, kPickHat, 3, kPickCmd);
    const int rows = std::abs(f.grid.rowOfPitch(kPickKick) - f.grid.rowOfPitch(kPickHat)) + 1;
    EXPECT_EQ(f.grid.getSelectedCellCount(), rows * 4);
    EXPECT_TRUE(f.grid.isCellSelected(f.grid.rowOfPitch(kPickSnare), 3));
    EXPECT_EQ(f.c().notes.size(), 5u) << "selecting writes nothing";
    EXPECT_FALSE(f.undo.canUndo());
    EXPECT_TRUE(f.grid.getLastAnnouncement().contains("2 hits"));
    EXPECT_TRUE(f.grid.getAccessibilityValueText().contains("in the selection"));
}

TEST(DrumMachineSelectionTest, CmdClickAddsAndRemovesOneHitAndNeverRemovesTheNote) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.add(kPickKick, 4);
    f.settle();
    f.click(kPickKick, 0, kPickCmd);
    f.click(kPickKick, 4, kPickCmd);
    EXPECT_EQ(f.grid.getSelectedCellCount(), 2);
    f.click(kPickKick, 0, kPickCmd);
    EXPECT_EQ(f.grid.getSelectedCellCount(), 1);
    f.click(kPickKick, 2, kPickCmd); // empty: nothing to add
    EXPECT_EQ(f.grid.getSelectedCellCount(), 1);
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 4}));
}

TEST(DrumMachineSelectionTest, ShiftArrowsExtendFromTheFocusAndAPlainArrowDropsTheSelection) {
    DrumPickFixture f;
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 2});
    EXPECT_TRUE(f.press(juce::KeyPress::rightKey, kPickShift));
    EXPECT_TRUE(f.press(juce::KeyPress::rightKey, kPickShift));
    EXPECT_EQ(f.grid.getSelectedCellCount(), 3);
    EXPECT_TRUE(f.press(juce::KeyPress::leftKey, kPickShift));
    EXPECT_EQ(f.grid.getSelectedCellCount(), 2) << "the far end moves back";
    EXPECT_TRUE(f.press(juce::KeyPress::rightKey));
    EXPECT_EQ(f.grid.getSelectedCellCount(), 0);
}

TEST(DrumMachineSelectionTest, EscapeCancelsTheDragThenClearsTheSelectionThenCloses) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.settle();
    bool closed = false;
    f.grid.onCloseRequested = [&] { closed = true; };
    f.drag(kPickKick, 0, kPickKick, 1, kPickCmd);
    const auto from = f.centre(kPickKick, 0), to = f.centre(kPickKick, 8);
    f.grid.mouseDown(leftClick(f.grid, from, kPickAlt));
    f.grid.mouseDrag(leftDrag(f.grid, to, from, kPickAlt));
    EXPECT_TRUE(f.grid.isCopyDragging());
    EXPECT_TRUE(f.press(juce::KeyPress::escapeKey));
    EXPECT_FALSE(f.grid.isCopyDragging());
    EXPECT_EQ(f.grid.getSelectedCellCount(), 2);
    f.grid.mouseUp(leftDrag(f.grid, to, from, kPickAlt));
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0})) << "a cancelled drag writes nothing";
    EXPECT_TRUE(f.press(juce::KeyPress::escapeKey));
    EXPECT_EQ(f.grid.getSelectedCellCount(), 0);
    EXPECT_FALSE(closed);
    EXPECT_TRUE(f.press(juce::KeyPress::escapeKey));
    EXPECT_TRUE(closed);
}

TEST(DrumMachineSelectionTest, ChangingTheGridOrUndoingOrAnotherClipClearsTheSelection) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.settle();
    f.click(kPickKick, 0, kPickCmd);
    ASSERT_EQ(f.grid.getSelectedCellCount(), 1);
    f.doc.setClipStepsPerBar(f.clip, 32);
    EXPECT_EQ(f.grid.getSelectedCellCount(), 0);
    f.click(kPickKick, 0, kPickCmd);
    ASSERT_EQ(f.grid.getSelectedCellCount(), 1);
    f.click(kPickKick, 8); // a plain click drops it
    EXPECT_EQ(f.grid.getSelectedCellCount(), 0);
    f.click(kPickKick, 0, kPickCmd);
    f.undo.undo();
    EXPECT_EQ(f.grid.getSelectedCellCount(), 0);
    f.click(kPickKick, 0, kPickCmd);
    ASSERT_EQ(f.grid.getSelectedCellCount(), 1);
    const auto other = f.doc.addClip(f.doc.getTracks()[0].id, 8.0, 4.0, "Beat 2");
    f.grid.openClip(other);
    EXPECT_EQ(f.grid.getSelectedCellCount(), 0);
}

TEST(DrumMachineSelectionTest, ARowThatGoesAwayLeavesTheSelection) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.add(81, 0); // a pitch with no lane of its own: its row lasts as long as its note
    f.settle();
    f.click(kPickKick, 0, kPickCmd);
    f.click(81, 0, kPickCmd);
    ASSERT_EQ(f.grid.getSelectedCellCount(), 2);
    ASSERT_TRUE(f.doc.removeNote(f.noteAt(81, 0.0)->id));
    ASSERT_LT(f.grid.rowOfPitch(81), 0);
    EXPECT_EQ(f.grid.getSelectedCellCount(), 1);
}

TEST(DrumMachineCopyTest, OptionDragCopiesTheBoxReplacingWhatItLandsOnAsOneUndoStep) {
    DrumPickFixture f;
    f.add(kPickKick, 0, 90);
    f.add(kPickSnare, 2, 80);
    f.add(kPickKick, 8, 20); // replaced
    f.add(kPickHat, 9, 40);  // the copied cell at step 9 is empty, so it stays
    f.settle();
    f.drag(kPickKick, 0, kPickHat, 3, kPickCmd);
    f.drag(kPickKick, 0, kPickKick, 8, kPickAlt);
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 8}));
    EXPECT_EQ(f.stepsOf(kPickSnare), (PickedSteps{2, 10}));
    EXPECT_EQ(f.stepsOf(kPickHat), (PickedSteps{9}));
    ASSERT_NE(f.noteAt(kPickKick, 2.0), nullptr);
    EXPECT_EQ(f.noteAt(kPickKick, 2.0)->velocity, 90);
    EXPECT_TRUE(f.grid.isCellSelected(f.grid.rowOfPitch(kPickKick), 8)) << "the copy is selected";
    EXPECT_FALSE(f.grid.isCellSelected(f.grid.rowOfPitch(kPickKick), 0));
    f.undo.undo();
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 8}));
    EXPECT_EQ(f.noteAt(kPickKick, 2.0)->velocity, 20);
    EXPECT_EQ(f.stepsOf(kPickSnare), (PickedSteps{2}));
    EXPECT_FALSE(f.undo.canUndo()) << "one step for the whole drop";
}

TEST(DrumMachineCopyTest, AnOverlappingOptionDragCopiesTheSourcesAsTheyWere) {
    DrumPickFixture f;
    f.add(kPickKick, 0, 30);
    f.add(kPickKick, 1, 60);
    f.add(kPickKick, 2, 90);
    f.settle();
    f.drag(kPickKick, 0, kPickKick, 2, kPickCmd);
    f.drag(kPickKick, 0, kPickKick, 1, kPickAlt);
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 1, 2, 3}));
    EXPECT_EQ(f.noteAt(kPickKick, 0.25)->velocity, 30);
    EXPECT_EQ(f.noteAt(kPickKick, 0.5)->velocity, 60);
    EXPECT_EQ(f.noteAt(kPickKick, 0.75)->velocity, 90);
}

TEST(DrumMachineCopyTest, OptionDragOnAHitOutsideTheSelectionCopiesThatHitAndAPressWithoutADragDoesNothing) {
    DrumPickFixture f;
    f.add(kPickSnare, 1);
    f.settle();
    f.click(kPickSnare, 1, kPickAlt);
    EXPECT_EQ(f.stepsOf(kPickSnare), (PickedSteps{1})) << "an Option-click never removes";
    EXPECT_FALSE(f.undo.canUndo());
    f.drag(kPickSnare, 1, kPickHat, 5, kPickAlt);
    EXPECT_EQ(f.stepsOf(kPickSnare), (PickedSteps{1}));
    EXPECT_EQ(f.stepsOf(kPickHat), (PickedSteps{5})) << "dragged onto another drum's row";
}

TEST(DrumMachineCopyTest, EveryPerHitSettingAndEveryStackedHitSurvivesACopyAfterTheGridChanged) {
    DrumPickFixture f;
    auto note = makeNote(0.0, kPickKick, 0.2);
    note.velocity = 77;
    note.chance = 40;
    note.repeat = 3;
    note.flam = true;
    note.nudge = 0.2;
    note.muted = true;
    note.condHit = 2;
    note.condOf = 3;
    f.doc.addNote(f.clip, note);
    auto second = note;
    second.startBeat = 0.1; // the same 1/16 cell
    second.velocity = 50;
    f.doc.addNote(f.clip, second);
    f.settle();
    const auto source = *f.noteAt(kPickKick, 0.0);
    ASSERT_TRUE(source.repeatStep.isSet());
    ASSERT_TRUE(source.nudgeStep.isSet());
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 0});
    ASSERT_TRUE(f.grid.copySelection());
    f.doc.setClipStepsPerBar(f.clip, 8);
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 2});
    ASSERT_TRUE(f.grid.pasteSelection());
    const auto* copy = f.noteAt(kPickKick, 1.0);
    ASSERT_NE(copy, nullptr);
    ASSERT_NE(f.noteAt(kPickKick, 1.1), nullptr) << "both hits of the cell travel";
    EXPECT_EQ(copy->velocity, source.velocity);
    EXPECT_EQ(copy->chance, 40);
    EXPECT_EQ(copy->repeat, 3);
    EXPECT_TRUE(copy->flam);
    EXPECT_DOUBLE_EQ(copy->nudge, 0.2);
    EXPECT_TRUE(copy->muted);
    EXPECT_EQ(copy->condHit, 2);
    EXPECT_EQ(copy->condOf, 3);
    EXPECT_DOUBLE_EQ(copy->lengthBeats, source.lengthBeats);
    EXPECT_EQ(copy->repeatStep.isSet(), source.repeatStep.isSet());
    EXPECT_DOUBLE_EQ(copy->repeatStep.beats(4.0), source.repeatStep.beats(4.0)) << "not re-derived from the new grid";
    EXPECT_DOUBLE_EQ(copy->nudgeStep.beats(4.0), source.nudgeStep.beats(4.0));
}

TEST(DrumMachineCopyTest, TwoFineStepsPastedOnACoarserGridBothLand) {
    DrumPickFixture f;
    f.doc.setClipStepsPerBar(f.clip, 32);
    f.doc.addNote(f.clip, makeNote(0.0, kPickKick, 0.125));
    f.doc.addNote(f.clip, makeNote(0.125, kPickKick, 0.125));
    f.settle();
    f.drag(kPickKick, 0, kPickKick, 1, kPickCmd);
    ASSERT_TRUE(f.grid.copySelection());
    f.doc.setClipStepsPerBar(f.clip, 16);
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 4});
    ASSERT_TRUE(f.grid.pasteSelection());
    EXPECT_NE(f.noteAt(kPickKick, 1.0), nullptr);
    EXPECT_NE(f.noteAt(kPickKick, 1.125), nullptr) << "both share a 1/16 step, neither replaces the other";
}

// Inside the timeline panel the Cmd arrows are the grid's before they are the playhead's glide, at both ends too.
TEST(DrumMachineCopyTest, CommandArrowsStayInTheGridInsideTheTimelinePanel) {
    TimelineDoc doc;
    AppUndoManager undo;
    synth::TransportService transport;
    synth::ui::TimelinePanelComponent panel;
    ShortcutManager manager;
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
    panel.setSize(1200, 360);
    panel.setTransport(&transport);
    panel.setTimelineDoc(&doc);
    panel.setUndoManager(&undo);
    panel.setShortcutManager(&manager);
    panel.getDrumMachine().setShortcutManager(&manager);
    const auto track = doc.addTrack(TrackKind::Midi, "Drums");
    const auto clip = doc.addClip(track, 0.0, 4.0, "Beat 1");
    panel.openDrumMachine(clip);
    auto& grid = panel.getDrumMachine();
    ASSERT_TRUE(grid.isOpen());
    const auto dispatch = [&](int code) {
        const juce::KeyPress key(code, juce::ModifierKeys(kPickCmd), 0);
        for (juce::Component* c = &grid; c != nullptr; c = c->getParentComponent()) {
            if (c->keyPressed(key))
                return c == &grid;
        }
        return false;
    };
    grid.setFocusCell({0, 0});
    EXPECT_TRUE(dispatch(juce::KeyPress::leftKey)) << "nothing to carry at the first step, still consumed";
    grid.setFocusCell({0, grid.getStepCount() - 1});
    EXPECT_TRUE(dispatch(juce::KeyPress::rightKey));
}

TEST(DrumMachineCopyTest, DuplicateRepeatsTheWholeBoxRightAfterItselfAndChains) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.settle();
    f.drag(kPickKick, 0, kPickKick, 3, kPickCmd); // three empty cells after the hit: the box is what repeats
    ASSERT_TRUE(f.grid.duplicateSelection());
    ASSERT_TRUE(f.grid.duplicateSelection());
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 4, 8}));
    EXPECT_TRUE(f.grid.getLastAnnouncement().startsWith("Duplicated 1 hit"));
    f.undo.undo();
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 4}));
    f.undo.undo();
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0}));
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineCopyTest, OptionDragThenDuplicateThenTwoUndos) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.settle();
    f.drag(kPickKick, 0, kPickKick, 3, kPickCmd);
    f.drag(kPickKick, 0, kPickKick, 4, kPickAlt);
    ASSERT_TRUE(f.grid.duplicateSelection());
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 4, 8}));
    f.undo.undo();
    f.undo.undo();
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0}));
}

TEST(DrumMachineCopyTest, NothingIsWrittenPastADrumsEndOrPastTheClipAndNoEmptyUndoStepIsLeft) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.add(kPickKick, 1);
    f.add(kPickKick, 6); // past the end set below: hidden, so never copied
    f.settle();
    f.grid.setRowLength(kPickKick, 4);
    f.undo.clearUndoHistory();
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 0});
    ASSERT_TRUE(f.grid.copySelection());
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 5});
    EXPECT_FALSE(f.grid.pasteSelection());
    EXPECT_FALSE(f.undo.canUndo()) << "nothing landed";

    f.drag(kPickSnare, 0, kPickSnare, 15, kPickCmd);
    EXPECT_FALSE(f.grid.duplicateSelection()) << "the whole next block is past the clip's end";
    EXPECT_FALSE(f.undo.canUndo());

    f.drag(kPickKick, 0, kPickKick, 7, kPickCmd);
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 0});
    ASSERT_TRUE(f.grid.copySelection());
    f.grid.setRowLength(kPickKick, 0);
    f.undo.clearUndoHistory();
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 8});
    ASSERT_TRUE(f.grid.pasteSelection());
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 1, 6, 8, 9})) << "the hidden hit at step 6 was not captured";
}

TEST(DrumMachineCopyTest, ADropWhereItStartedLeavesNoUndoStep) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.settle();
    const auto from = f.centre(kPickKick, 0), away = f.centre(kPickKick, 3);
    f.grid.mouseDown(leftClick(f.grid, from, kPickAlt));
    f.grid.mouseDrag(leftDrag(f.grid, away, from, kPickAlt));
    f.grid.mouseDrag(leftDrag(f.grid, from, from, kPickAlt));
    f.grid.mouseUp(leftDrag(f.grid, from, from, kPickAlt));
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineCopyTest, CutAndDeleteActOnTheSelectionElseTheFocusCell) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.add(kPickKick, 1);
    f.add(kPickKick, 5);
    f.settle();
    f.drag(kPickKick, 0, kPickKick, 1, kPickCmd);
    ASSERT_TRUE(f.grid.cutSelection());
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{5}));
    f.undo.undo();
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 1, 5}));
    f.drag(kPickKick, 0, kPickKick, 1, kPickCmd);
    EXPECT_TRUE(f.press(juce::KeyPress::deleteKey));
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{5}));
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 5});
    EXPECT_TRUE(f.press(juce::KeyPress::backspaceKey));
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{}));
}

TEST(DrumMachineCopyTest, AHeaderControlWithTheFocusKeepsTheClipboardKeysOff) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.settle();
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 0});
    ASSERT_TRUE(f.grid.canCopySelection());
    f.grid.addToDesktop(juce::ComponentPeer::windowIsTemporary);
    f.grid.setVisible(true);
    f.grid.grabKeyboardFocus();
    f.grid.getTabWalk().keyPressed(juce::KeyPress(juce::KeyPress::tabKey), &f.grid);
    if (f.grid.getTabWalk().focusedStop() == nullptr) {
        f.grid.removeFromDesktop();
        GTEST_SKIP() << "this machine gives a test window no keyboard focus";
    }
    EXPECT_FALSE(f.grid.canCopySelection());
    EXPECT_FALSE(f.grid.copySelection());
    EXPECT_FALSE(f.grid.duplicateSelection());
    EXPECT_FALSE(f.grid.cutSelection());
    EXPECT_FALSE(f.grid.pasteSelection());
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0}));
    f.grid.removeFromDesktop();
}

TEST(DrumMachineCopyTest, CommandArrowsChangeLoudnessAndCarryWhereShiftArrowsSelect) {
    DrumPickFixture f;
    f.add(kPickKick, 0);
    f.settle();
    f.grid.setFocusCell({f.grid.rowOfPitch(kPickKick), 0});
    EXPECT_TRUE(f.press(juce::KeyPress::upKey, kPickCmd));
    EXPECT_EQ(f.noteAt(kPickKick, 0.0)->velocity, 110);
    EXPECT_TRUE(f.press(juce::KeyPress::downKey, kPickCmd));
    EXPECT_EQ(f.noteAt(kPickKick, 0.0)->velocity, 100);
    EXPECT_TRUE(f.press(juce::KeyPress::rightKey, kPickCmd));
    EXPECT_EQ(f.stepsOf(kPickKick), (PickedSteps{0, 1}));
    EXPECT_TRUE(f.press(juce::KeyPress::leftKey, kPickCmd));
}

TEST(DrumMachineCopyTest, AnInstallThatSavedTheOldShiftChordsMovesThemButKeepsAUsersOwnBinding) {
    juce::ApplicationProperties props;
    props.setStorageParameters(synth::test::userSettingsTestOptions());
    PersistedKeysGuard guard({"shortcut_drumMachineLouder", "shortcut_drumMachineSofter",
                              "shortcut_drumMachineCarryRight", "shortcut_drumMachineCarryLeft",
                              "shortcutMigration_drumCmdArrows"});
    auto* settings = props.getUserSettings();
    ASSERT_NE(settings, nullptr);
    const juce::ModifierKeys shift(kPickShift);
    settings->setValue("shortcutMigration_drumCmdArrows", false);
    settings->setValue("shortcut_drumMachineLouder",
                       ShortcutManager::encodeKeyPress(juce::KeyPress(juce::KeyPress::upKey, shift, 0)));
    settings->setValue("shortcut_drumMachineCarryLeft", ShortcutManager::encodeKeyPress(juce::KeyPress('k', shift, 0)));
    settings->saveIfNeeded();

    ShortcutManager manager;
    manager.loadFromProperties(props);
    const juce::ModifierKeys command(kPickCmd);
    EXPECT_EQ(manager.getBinding("drumMachineLouder"), juce::KeyPress(juce::KeyPress::upKey, command, 0));
    EXPECT_EQ(manager.getBinding("drumMachineCarryLeft"), juce::KeyPress('k', shift, 0));
    EXPECT_EQ(manager.getBinding("drumMachineSelectUp"), juce::KeyPress(juce::KeyPress::upKey, shift, 0));
}

// The app's own Cmd+C / Cmd+V / Cmd+D / Cmd+X, with the drum grid holding the focus.
TEST_F(FocusArbitrationTest, TheClipboardCommandsReachTheDrumGridAndNotThePianoRoll) {
    MainComponent mc(std::make_unique<FocusMockProvider>());
    pinSnapOff(mc);
    auto& doc = mc.getTimelineDoc();
    const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
    const auto clip = doc.addClip(track, 0.0, 8.0, "Beat");
    doc.addNote(clip, synth::MidiNote{{}, 0.0, 0.25, kPickKick, 100, 1});
    mc.getTimelinePanel().openDrumMachine(clip);
    mc.simulateToggleBottomPanelClick();
    auto& drum = mc.getTimelinePanel().getDrumMachine();
    ASSERT_TRUE(drum.isOpen());
    drum.setFocusCell({drum.rowOfPitch(kPickKick), 0});
    mc.setFocusedComponentOverrideForTest(&drum);
    ASSERT_EQ(mc.resolveEditSurface(), MainComponent::EditSurface::PianoRoll);

    auto& cm = mc.getCommandManager();
    EXPECT_FALSE(commandIsActive(mc, AppCommands::pasteSelection));
    EXPECT_FALSE(commandIsActive(mc, AppCommands::repeatSelection));
    ASSERT_TRUE(cm.invokeDirectly(AppCommands::copySelection, false));
    drum.setFocusCell({drum.rowOfPitch(kPickKick), 4});
    ASSERT_TRUE(cm.invokeDirectly(AppCommands::pasteSelection, false));
    EXPECT_EQ(doc.getClip(clip)->notes.size(), 2u);
    ASSERT_TRUE(cm.invokeDirectly(AppCommands::duplicateSelection, false));
    EXPECT_EQ(doc.getClip(clip)->notes.size(), 3u);
    ASSERT_TRUE(cm.invokeDirectly(AppCommands::cutSelection, false));
    EXPECT_EQ(doc.getClip(clip)->notes.size(), 2u);
    ASSERT_TRUE(cm.invokeDirectly(AppCommands::selectAllModules, false));
    EXPECT_GT(drum.getSelectedCellCount(), 16);
}

// The one multi-select rule on the drum grid (../MultiSelectGestureRule.h); the other editors run it in
// ../MultiSelectGestureTests.cpp, which does not include this widely reached header.
namespace multi_select_gesture_tests {

// Kick hits on steps 1, 5 and 9. A plain click on a hit removes it, so picking one is a Cmd-click.
struct DrumAdapter {
    static constexpr bool kPlainDragIsTaken = true;
    static constexpr int kKick = 36;
    synth::TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::DrumMachineComponent grid;
    std::unique_ptr<drum_test::DocFollower> follower;

    DrumAdapter() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        const auto track = doc.addTrack(synth::TrackKind::Midi, "Drums");
        const auto clip = doc.addClip(track, 0.0, 4.0, "Beat");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 320);
        for (const int step : {1, 5, 9}) {
            synth::MidiNote note;
            note.startBeat = step * 0.25;
            note.pitch = kKick;
            note.lengthBeats = 0.25;
            doc.addNote(clip, note);
        }
        grid.openClip(clip);
        follower = std::make_unique<drum_test::DocFollower>(doc, grid);
        grid.refreshFromDoc();
    }
    juce::Point<float> centre(int step) { return grid.cellBounds(grid.rowOfPitch(kKick), step).getCentre().toFloat(); }
    juce::Component& surface() { return grid; }
    juce::Point<float> boxFrom(int i) { return centre(i * 4); }
    juce::Point<float> boxTo(int j) { return centre(j * 4 + 2); }
    void click(int i, int mods) { clickAt(grid, centre(i * 4 + 1), mods == 0 ? kCmd : mods); }
    bool selected(int i) { return grid.isCellSelected(grid.rowOfPitch(kKick), i * 4 + 1); }
};

INSTANTIATE_TYPED_TEST_SUITE_P(DrumGrid, MultiSelectGesture, ::testing::Types<DrumAdapter>);

} // namespace multi_select_gesture_tests
