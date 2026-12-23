// AskSynthyPianoRollTests.cpp -- the piano roll's note right-click menu: a real right-button press on a note opens
// the menu with "Ask Synthy about this" (picking it selects a note that was not selected), a press on empty grid opens
// none, and the keyboard's open-menu key reaches the same menu for the focused note.

#include "../PianoRoll/PianoRollTestHelpers.h"
#include "AskSynthyTestSupport.h"
#include "UI/PianoRoll/PianoRollComponent/PianoRollNoteMenu.h"

namespace {

juce::MouseEvent rightPress(PianoRollComponent& roll, juce::Point<float> pos) {
    return makeRollMouseEvent(roll, pos, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), false, pos);
}

// Takes the note menu for the test and gives the real popup back after it.
struct NoteMenuHook {
    explicit NoteMenuHook(std::function<void(juce::PopupMenu&)> hook) {
        synth::ui::pianoroll::noteMenuHookForTest() = std::move(hook);
    }
    ~NoteMenuHook() { synth::ui::pianoroll::noteMenuHookForTest() = nullptr; }
};

struct NoteBed {
    PianoRollFixture f;
    NoteId a, b;
    NoteBed() {
        const auto trackId = f.doc.addTrack(TrackKind::Midi, "Track 1");
        const auto clip = f.doc.addClip(trackId, 0.0, 16.0, "Clip");
        a = f.doc.addNote(clip, makeNote(1.0, 60, 1.0));
        b = f.doc.addNote(clip, makeNote(6.0, 64, 1.0));
        f.open(clip);
    }
    juce::Point<float> centreOfNote(NoteId id) {
        const auto rect = f.roll.getNoteRect(id);
        return {(float)rect.getCentreX(), (float)rect.getCentreY()};
    }
};

} // namespace

TEST(AskSynthyPianoRoll, ARightPressOnANoteOpensAMenuWithTheItemAndPickingSelectsThatNote) {
    asktest::HandlerGuard guard;
    NoteBed bed;
    bed.f.roll.getSelectionForTest().setSelection({bed.b});
    int shown = 0;
    juce::PopupMenu captured;
    NoteMenuHook hook([&](juce::PopupMenu& menu) {
        ++shown;
        captured = menu;
    });
    bed.f.roll.mouseDown(rightPress(bed.f.roll, bed.centreOfNote(bed.a)));
    ASSERT_EQ(shown, 1) << "a right press on a note opens the note menu";
    EXPECT_FALSE(bed.f.undo.canUndo()) << "opening a menu edits nothing";

    const auto item = asktest::findAskItem(captured);
    ASSERT_TRUE(item.has_value());
    item->action();
    EXPECT_TRUE(bed.f.roll.getSelectionForTest().contains(bed.a));
    EXPECT_EQ(bed.f.roll.getSelectionForTest().size(), 1) << "the note not selected was asked about alone";
    EXPECT_EQ(guard.asks.size(), 1u);
}

TEST(AskSynthyPianoRoll, ANoteInAMultiSelectionKeepsTheWholeSelection) {
    asktest::HandlerGuard guard;
    NoteBed bed;
    bed.f.roll.getSelectionForTest().setSelection({bed.a, bed.b});
    asktest::findAskItem(bed.f.roll.buildNoteContextMenu(bed.a))->action();
    EXPECT_EQ(bed.f.roll.getSelectionForTest().size(), 2);
}

TEST(AskSynthyPianoRoll, EmptyGridAndAnUnwiredAppOpenNoMenu) {
    NoteBed bed;
    int shown = 0;
    NoteMenuHook hook([&](juce::PopupMenu&) { ++shown; });
    {
        asktest::HandlerGuard guard;
        bed.f.roll.mouseDown(rightPress(bed.f.roll, pointAt(bed.f.roll, 12.0, 70)));
        EXPECT_EQ(shown, 0) << "an empty-grid right press opens no menu";
    }
    bed.f.roll.mouseDown(rightPress(bed.f.roll, bed.centreOfNote(bed.a)));
    EXPECT_EQ(shown, 0) << "with no AI panel wired the menu would be empty, so none opens";
}

TEST(AskSynthyPianoRoll, TheOpenMenuKeyOpensTheSameMenuForTheFocusedNote) {
    asktest::HandlerGuard guard;
    NoteBed bed;
    int shown = 0;
    NoteMenuHook hook([&](juce::PopupMenu& menu) {
        ++shown;
        EXPECT_TRUE(asktest::findAskItem(menu).has_value());
    });
    EXPECT_FALSE(bed.f.roll.showContextMenuForKeyboardFocus()) << "no focused note: the key is left alone";
    bed.f.roll.getSelectionForTest().setSelection({bed.a});
    EXPECT_TRUE(bed.f.roll.showContextMenuForKeyboardFocus());
    EXPECT_EQ(shown, 1);
}
