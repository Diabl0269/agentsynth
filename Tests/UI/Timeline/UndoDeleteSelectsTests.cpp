// UndoDeleteSelectsTests.cpp -- Cmd+Z of a Delete puts the thing back selected, the keys standing on it (bug kind
// undo-drops-selection; the point editors' half is UndoKeepsSelection.UndoOfADeleteSelectsTheReturnedDots in
// AutomationLanesUndoGlideTests.cpp and the PointEditorBehaviourMatrix column undo-delete-reselects).
// One table row per selectable surface of the timeline panel, each driven through the real key handler and the real
// AppUndoManager inside a real TimelinePanelComponent (so the document change reaches the surface as it does in the
// app): a piano-roll note, a drum-machine step, a timeline clip and a track. The returned item keeps its id (asserted),
// so a selection that merely survived could not pass. Redo mirrors what the surface's own Delete does.

#include "../PianoRoll/PianoRollTestHelpers.h"
#include "AppUndoManager.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"

using synth::ui::DrumMachineComponent;
using synth::ui::TimelinePanelComponent;

namespace {

juce::KeyPress deleteKey() { return juce::KeyPress(juce::KeyPress::deleteKey, juce::ModifierKeys::noModifiers, 0); }

struct PanelScene {
    TimelineDoc doc;
    AppUndoManager undo;
    synth::TransportService transport;
    TimelinePanelComponent panel;

    PanelScene() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        panel.setSize(1200, 500);
        panel.setTimelineDoc(&doc);
        panel.setUndoManager(&undo);
        panel.setTransport(&transport);
    }
};

} // namespace

TEST(UndoKeepsSelection, UndoOfAPianoRollNoteDeleteSelectsTheReturnedNote) {
    PanelScene f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Lead");
    const auto clip = f.doc.addClip(track, 0.0, 8.0, "Lead");
    const auto first = f.doc.addNote(clip, makeNote(1.0, 60, 1.0));
    const auto second = f.doc.addNote(clip, makeNote(4.0, 64, 1.0));
    f.panel.openPianoRoll(clip);
    auto& roll = f.panel.getPianoRoll();
    ASSERT_TRUE(roll.isOpen());

    roll.getSelectionForTest().setSelection({second});
    f.undo.beginNewTransaction();
    ASSERT_TRUE(roll.keyPressed(deleteKey()));
    ASSERT_EQ(f.doc.getClip(clip)->notes.size(), 1u);
    EXPECT_TRUE(roll.getSelectionForTest().isEmpty());

    ASSERT_TRUE(f.undo.undo());
    ASSERT_EQ(f.doc.getClip(clip)->notes.size(), 2u);
    ASSERT_NE(f.doc.getNote(second), nullptr) << "the note comes back under its own id";
    EXPECT_TRUE(roll.getSelectionForTest().contains(second)) << "the returned note is selected";
    EXPECT_EQ(roll.getSelectionForTest().size(), 1);
    EXPECT_EQ(roll.getFocusedNote(), second) << "and is the focused note, so Alt+arrows and Delete act on it";

    ASSERT_TRUE(f.undo.redo());
    EXPECT_TRUE(roll.getSelectionForTest().isEmpty()) << "redo deletes it again, as Delete leaves nothing selected";
    ASSERT_TRUE(f.undo.undo());
    ASSERT_TRUE(roll.keyPressed(deleteKey()));
    EXPECT_EQ(f.doc.getClip(clip)->notes.size(), 1u) << "the keys act on the returned note";
    EXPECT_NE(f.doc.getNote(first), nullptr);
}

TEST(UndoKeepsSelection, UndoOfAPianoRollMultiNoteDeleteSelectsEveryReturnedNote) {
    PanelScene f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Lead");
    const auto clip = f.doc.addClip(track, 0.0, 8.0, "Lead");
    const auto a = f.doc.addNote(clip, makeNote(1.0, 60, 1.0));
    const auto b = f.doc.addNote(clip, makeNote(2.0, 62, 1.0));
    f.doc.addNote(clip, makeNote(4.0, 64, 1.0));
    f.panel.openPianoRoll(clip);
    auto& roll = f.panel.getPianoRoll();

    roll.getSelectionForTest().setSelection({a, b});
    f.undo.beginNewTransaction();
    ASSERT_TRUE(roll.keyPressed(deleteKey()));
    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(roll.getSelectionForTest().size(), 2);
    EXPECT_TRUE(roll.getSelectionForTest().contains(a));
    EXPECT_TRUE(roll.getSelectionForTest().contains(b));
}

// A paste, a duplicate or an edit from another view adds notes without an undo: they never take the selection.
TEST(UndoKeepsSelection, ANoteAddedWithoutAnUndoDoesNotTakeTheSelection) {
    PanelScene f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Lead");
    const auto clip = f.doc.addClip(track, 0.0, 8.0, "Lead");
    const auto first = f.doc.addNote(clip, makeNote(1.0, 60, 1.0));
    f.panel.openPianoRoll(clip);
    auto& roll = f.panel.getPianoRoll();
    roll.getSelectionForTest().setSelection({first});

    f.doc.addNote(clip, makeNote(4.0, 64, 1.0));
    EXPECT_EQ(roll.getSelectionForTest().size(), 1);
    EXPECT_TRUE(roll.getSelectionForTest().contains(first));
}

TEST(UndoKeepsSelection, UndoOfADrumStepDeleteMovesTheFocusToTheReturnedStep) {
    PanelScene f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Drums");
    const auto clip = f.doc.addClip(track, 0.0, 4.0, "Beat 1");
    ASSERT_TRUE(f.doc.setClipStepsPerBar(clip, 16));
    f.doc.addNote(clip, makeNote(0.0, 36, 0.25));
    f.doc.addNote(clip, makeNote(1.0, 36, 0.25));
    f.panel.openDrumMachine(clip);
    auto& grid = f.panel.getDrumMachine();
    const int row = grid.rowOfPitch(36);
    ASSERT_GE(row, 0);

    grid.setFocusCell({row, 4}); // the kick on beat 2 (step 4 of 16)
    f.undo.beginNewTransaction();
    ASSERT_TRUE(grid.keyPressed(deleteKey()));
    ASSERT_EQ(f.doc.getClip(clip)->notes.size(), 1u);
    grid.setFocusCell({row, 9}); // the user moves on before changing their mind
    ASSERT_TRUE(f.undo.undo());
    ASSERT_EQ(f.doc.getClip(clip)->notes.size(), 2u);
    EXPECT_EQ(grid.getFocusCell(), (DrumMachineComponent::Cell{row, 4})) << "the focus stands on the returned step";

    grid.setFocusCell({row, 9});
    ASSERT_TRUE(f.undo.redo());
    EXPECT_EQ(grid.getFocusCell(), (DrumMachineComponent::Cell{row, 9})) << "redo leaves the focus where it is";
}

TEST(UndoKeepsSelection, UndoOfAClipDeleteSelectsTheReturnedClip) {
    PanelScene f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Lead");
    const auto first = f.doc.addClip(track, 0.0, 4.0, "A");
    const auto second = f.doc.addClip(track, 8.0, 4.0, "B");
    auto& lane = f.panel.getClipLaneArea();
    auto& selection = f.panel.getClipSelection();

    selection.setSelection({second});
    f.undo.beginNewTransaction();
    ASSERT_TRUE(lane.keyPressed(deleteKey()));
    ASSERT_EQ(f.doc.getTracks()[0].clips.size(), 1u);
    EXPECT_TRUE(selection.isEmpty());

    ASSERT_TRUE(f.undo.undo());
    ASSERT_EQ(f.doc.getTracks()[0].clips.size(), 2u);
    ASSERT_NE(f.doc.getClip(second), nullptr) << "the clip comes back under its own id";
    EXPECT_TRUE(selection.contains(second)) << "the returned clip is selected";
    EXPECT_EQ(selection.size(), 1);

    ASSERT_TRUE(f.undo.redo());
    EXPECT_TRUE(selection.isEmpty()) << "redo deletes it again, as Delete leaves nothing selected";
    ASSERT_TRUE(f.undo.undo());
    ASSERT_TRUE(lane.keyPressed(deleteKey())) << "the keys act on the returned clip";
    EXPECT_EQ(f.doc.getTracks()[0].clips.size(), 1u);
    EXPECT_NE(f.doc.getClip(first), nullptr);
}

// In keyboard clip mode the cursor is the keyboard clip: the undo puts it back on the returned clip.
TEST(UndoKeepsSelection, UndoOfAClipDeleteInKeyboardModeStandsOnTheReturnedClip) {
    PanelScene f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Lead");
    f.doc.addClip(track, 0.0, 4.0, "A");
    const auto second = f.doc.addClip(track, 8.0, 4.0, "B");
    auto& lane = f.panel.getClipLaneArea();

    lane.setKeyboardClip(second);
    ASSERT_EQ(lane.getKeyboardClip(), second);
    f.undo.beginNewTransaction();
    ASSERT_TRUE(lane.keyPressed(deleteKey()));
    ASSERT_FALSE(lane.getKeyboardClip().isValid());

    ASSERT_TRUE(f.undo.undo());
    EXPECT_EQ(lane.getKeyboardClip(), second);
    EXPECT_TRUE(f.panel.getClipSelection().contains(second));
}

TEST(UndoKeepsSelection, UndoOfATrackDeleteSelectsAndFocusesTheReturnedTrack) {
    PanelScene f;
    const auto first = f.doc.addTrack(TrackKind::Midi, "Bass");
    const auto second = f.doc.addTrack(TrackKind::Midi, "Lead");
    f.doc.addTrack(TrackKind::Midi, "Pad");

    f.panel.selectTracks({second}, second);
    ASSERT_TRUE(f.panel.isTrackSelected(second));
    f.undo.beginNewTransaction();
    f.undo.recordTimelineChange(f.doc, [&] { f.doc.removeTrack(second); });
    ASSERT_EQ(f.doc.getTracks().size(), 2u);
    EXPECT_FALSE(f.panel.isTrackSelected(second));

    ASSERT_TRUE(f.undo.undo());
    ASSERT_EQ(f.doc.getTracks().size(), 3u);
    EXPECT_TRUE(f.panel.isTrackSelected(second)) << "the returned track is selected";
    EXPECT_EQ(f.panel.getSelectedTrackId(), second) << "and is the focused row";
    EXPECT_FALSE(f.panel.isTrackSelected(first));
    EXPECT_EQ(f.panel.selectedTracks().size(), 1u);

    ASSERT_TRUE(f.undo.redo());
    EXPECT_FALSE(f.panel.isTrackSelected(second));
}
