// Piano-roll notes grow in and shrink away on undo and redo (UI/PianoRoll/NotePresence), and land at once otherwise.

#include "PianoRollTestHelpers.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/PianoRoll/NoteGlide.h"

namespace {

struct PresenceFixture : PianoRollFixture {
    ClipId clip;
    NoteId first, second;

    PresenceFixture() {
        const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
        clip = doc.addClip(track, 0.0, 8.0, "Clip");
        first = doc.addNote(clip, makeNote(0.0, 60));
        second = doc.addNote(clip, makeNote(2.0, 62));
        open(clip);
        roll.noteGlideForTest().forceAnimateForTest(true);
    }
    synth::ui::pianoroll::NotePresence& presence() { return roll.noteGlideForTest().presence(); }
    void deleteSecond() {
        roll.getSelectionForTest().setSelection({second});
        ASSERT_TRUE(roll.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
        roll.refreshFromDoc();
    }
    void undoStep() {
        undo.undo();
        roll.refreshFromDoc();
    }
    void redoStep() {
        undo.redo();
        roll.refreshFromDoc();
    }
    int leaving() {
        int count = 0;
        presence().forEachLeaving([&](const synth::MidiNote&, bool) { ++count; });
        return count;
    }
};

struct ScopedReducedMotion {
    ScopedReducedMotion() { synth::ui::setReducedMotionForTest(true); }
    ~ScopedReducedMotion() { synth::ui::setReducedMotionForTest(std::nullopt); }
};

} // namespace

TEST(PianoRollNotePresence, ADirectDeleteLandsAtOnce) {
    PresenceFixture f;
    f.deleteSecond();
    EXPECT_FALSE(f.presence().isAnimating());
}

TEST(PianoRollNotePresence, AnUndoGrowsTheNoteBackAndARedoShrinksItFromWhereItIs) {
    PresenceFixture f;
    f.deleteSecond();
    f.undoStep();
    ASSERT_TRUE(f.presence().isAnimating());
    EXPECT_FLOAT_EQ(f.presence().lookFor(f.second).scale, 0.0f) << "starts from nothing";
    EXPECT_FLOAT_EQ(f.presence().lookFor(f.first).scale, 1.0f) << "a note that stayed does not move";
    f.presence().stepForTest(0.0);
    f.presence().stepForTest(40.0);
    const float part = f.presence().lookFor(f.second).scale;
    EXPECT_GT(part, 0.0f);
    f.redoStep();
    EXPECT_EQ(f.leaving(), 1) << "the removed note is still drawn";
    EXPECT_NEAR(f.presence().lookFor(f.second).scale, part, 0.02f) << "no jump on reversal";
}

TEST(PianoRollNotePresence, AShrinkEndsWithNothingLeftToDraw) {
    PresenceFixture f;
    f.deleteSecond();
    f.undoStep();
    f.presence().stepForTest(0.0);
    f.presence().stepForTest(500.0);
    f.redoStep();
    f.presence().stepForTest(0.0);
    f.presence().stepForTest(500.0);
    EXPECT_FALSE(f.presence().isAnimating());
    EXPECT_EQ(f.leaving(), 0);
}

TEST(PianoRollNotePresence, ReduceMotionFadesWithoutChangingSize) {
    const ScopedReducedMotion reduced;
    PresenceFixture f;
    f.deleteSecond();
    f.undoStep();
    f.presence().stepForTest(0.0);
    f.presence().stepForTest(40.0);
    const auto look = f.presence().lookFor(f.second);
    EXPECT_FLOAT_EQ(look.scale, 1.0f);
    EXPECT_GT(look.alpha, 0.0f);
    EXPECT_LT(look.alpha, 1.0f);
}

TEST(PianoRollNotePresence, TheShrinkingNoteIsPaintedAndClosingTheRollDropsIt) {
    PresenceFixture f;
    f.deleteSecond();
    f.undoStep();
    f.presence().stepForTest(0.0);
    f.presence().stepForTest(500.0);
    const auto rect = f.roll.getNoteRect(f.second);
    const auto whole = f.roll.createComponentSnapshot(f.roll.getLocalBounds());
    f.redoStep();
    const auto shrinking = f.roll.createComponentSnapshot(f.roll.getLocalBounds());
    EXPECT_EQ(whole.getPixelAt(rect.getCentreX(), rect.getCentreY()),
              shrinking.getPixelAt(rect.getCentreX(), rect.getCentreY()));
    f.roll.openClip(f.clip);
    EXPECT_FALSE(f.presence().isAnimating());
}

// Regression test for FRO3249: an undo that brought back a note out of view jumped the roll to it at once
TEST(PianoRollNotePresence, AReturnedNoteOutOfViewIsGlidedToNotJumpedTo) {
    PresenceFixture f;
    auto& tween = f.roll.getWheelForTest().tween();
    tween.setAnimateOffScreenForTest(true);
    f.roll.setHorizontalView(400.0, 6.0);
    f.roll.getSelectionForTest().setSelection({f.second});
    ASSERT_TRUE(f.roll.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    f.roll.refreshFromDoc();

    f.undoStep();

    const auto first = [&] { return f.roll.getRollViewState().firstVisibleBeat; };
    EXPECT_DOUBLE_EQ(first(), 6.0) << "nothing has moved yet";
    tween.stepForTest(0.0);
    tween.stepForTest(synth::ui::ScrollTweenRunner::kDurationMs * 0.25);
    EXPECT_LT(first(), 6.0);
    EXPECT_GT(first(), 2.0);
    tween.stepForTest(synth::ui::ScrollTweenRunner::kDurationMs);
    EXPECT_NEAR(first(), 2.0, 0.01) << "the returned note's start is at the left edge";
}
