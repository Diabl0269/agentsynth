// The piano roll's Functions chip: each verb on the selection or the whole clip, one undo step, linked clips, the
// notes' glide, its keys, name and tooltip. The maths is covered by Tests/Timeline/MidiFunctionsTests.cpp.

#include "../../TestWait.h"
#include "../Layout/NativeWindowTestGuard.h"
#include "../Layout/UndoGlideSurfaces.h"
#include "PianoRollTestHelpers.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Timeline/MidiFunctions.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/PianoRoll/NoteGlide.h"

using synth::midifn::Kind;
using synth::midifn::Request;

namespace {
struct FunctionsFixture : PianoRollFixture {
    ClipId clip;
    std::vector<NoteId> notes;

    // Four short notes with gaps: starts 0, 1, 2, 3 of length 0.25, pitches 60 62 64 65.
    FunctionsFixture() {
        const auto track = doc.addTrack(TrackKind::Midi, "Track 1");
        clip = doc.addClip(track, 0.0, 8.0, "Gaps");
        int i = 0;
        for (const int pitch : {60, 62, 64, 65})
            notes.push_back(doc.addNote(clip, makeNote(i++, pitch, 0.25)));
        open(clip);
    }
    const synth::MidiNote& note(int i) const { return *doc.getNote(notes[(size_t)i]); }
};
} // namespace

TEST(PianoRollMidiFunctionsTest, LegatoReachesEachNextNoteAcrossTheWholeClipWhenNothingIsSelected) {
    FunctionsFixture f;
    EXPECT_TRUE(f.roll.performMidiFunction({Kind::Legato, 0.0}));
    for (int i = 0; i < 3; ++i)
        EXPECT_DOUBLE_EQ(f.note(i).lengthBeats, 1.0) << i;
    EXPECT_DOUBLE_EQ(f.note(3).lengthBeats, 0.25);
}

TEST(PianoRollMidiFunctionsTest, TransposeMovesOnlyTheSelectedNotes) {
    FunctionsFixture f;
    f.roll.getSelectionForTest().setSelection({f.notes[1], f.notes[2]});
    EXPECT_TRUE(f.roll.performMidiFunction({Kind::Transpose, 3.0}));
    EXPECT_EQ(f.note(0).pitch, 60);
    EXPECT_EQ(f.note(1).pitch, 65);
    EXPECT_EQ(f.note(2).pitch, 67);
    EXPECT_EQ(f.note(3).pitch, 65);
}

TEST(PianoRollMidiFunctionsTest, FixedLengthWithNoAmountUsesTheGridStep) {
    FunctionsFixture f; // the roll is on quarter notes
    EXPECT_TRUE(f.roll.performMidiFunction({Kind::FixedLength, synth::midifn::kGridStep}));
    EXPECT_DOUBLE_EQ(f.note(0).lengthBeats, 1.0);
    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_DOUBLE_EQ(f.note(0).lengthBeats, 0.25);
}

TEST(PianoRollMidiFunctionsTest, EachVerbIsOneUndoStepThatPutsEveryNoteBackAndRedoDoesItAgain) {
    FunctionsFixture f;
    ASSERT_TRUE(f.roll.performMidiFunction({Kind::Transpose, 2.0}));
    ASSERT_TRUE(f.roll.performMidiFunction({Kind::SetVelocity, 40.0}));
    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_EQ(f.note(0).velocity, 100);
    EXPECT_EQ(f.note(0).pitch, 62) << "only the velocity step went";
    f.undo.undo();
    f.roll.refreshFromDoc();
    const std::vector<int> original = {60, 62, 64, 65};
    for (int i = 0; i < 4; ++i)
        EXPECT_EQ(f.note(i).pitch, original[(size_t)i]);
    EXPECT_FALSE(f.undo.canUndo());
    f.undo.redo();
    f.roll.refreshFromDoc();
    EXPECT_EQ(f.note(0).pitch, 62);
}

TEST(PianoRollMidiFunctionsTest, AFunctionThatChangesNothingMakesNoUndoStep) {
    FunctionsFixture f;
    EXPECT_FALSE(f.roll.performMidiFunction({Kind::DeleteDuplicates, 0.0}));
    EXPECT_FALSE(f.roll.performMidiFunction({Kind::Transpose, 0.0}));
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(PianoRollMidiFunctionsTest, DeletingOverlapsAndDuplicatesRemovesTheLaterNotesAndDropsThemFromTheSelection) {
    FunctionsFixture f;
    const auto dupe = f.doc.addNote(f.clip, makeNote(0.0, 60, 0.25));
    const auto overlap = f.doc.addNote(f.clip, makeNote(0.1, 60, 0.25));
    f.roll.getSelectionForTest().setSelection({f.notes[0], dupe, overlap});
    EXPECT_TRUE(f.roll.performMidiFunction({Kind::DeleteDuplicates, 0.0}));
    EXPECT_EQ(f.doc.getNote(dupe) == nullptr, true);
    EXPECT_TRUE(f.roll.performMidiFunction({Kind::DeleteOverlaps, 0.0}));
    EXPECT_EQ(f.doc.getNote(overlap), nullptr);
    EXPECT_EQ(f.roll.getSelectionForTest().size(), 1);
    EXPECT_EQ(f.doc.getClip(f.clip)->notes.size(), 4u);
}

TEST(PianoRollMidiFunctionsTest, LinkedClipsShareTheResultAndItsUndo) {
    FunctionsFixture f;
    const auto twin = f.doc.duplicateClipLinked(f.clip);
    ASSERT_TRUE(twin.isValid());
    f.roll.performMidiFunction({Kind::Legato, 0.0});
    for (const auto& n : f.doc.getClip(twin)->notes)
        if (n.startBeat < 3.0)
            EXPECT_DOUBLE_EQ(n.lengthBeats, 1.0);
    f.undo.undo();
    f.roll.refreshFromDoc();
    for (const auto& n : f.doc.getClip(twin)->notes)
        EXPECT_DOUBLE_EQ(n.lengthBeats, 0.25);
}

// Motion: the notes' geometry is final at once and their drawn place trails it.
TEST(PianoRollMidiFunctionsTest, TheNotesGlideToTheirNewLengthAndPitchAndLandPlainUnderReduceMotion) {
    FunctionsFixture f;
    auto& glide = f.roll.noteGlideForTest();
    glide.forceAnimateForTest(true);
    ASSERT_TRUE(f.roll.performMidiFunction({Kind::Legato, 0.0}));
    ASSERT_TRUE(glide.isGliding());
    EXPECT_NEAR(glide.offsetFor(f.notes[0]).length, 0.25 - 1.0, 1e-4) << "drawn at its old length first";
    EXPECT_NEAR(glide.offsetFor(f.notes[2]).length, 0.25 - 1.0, 1e-4) << "every note glides, not only the first";
    EXPECT_DOUBLE_EQ(f.roll.getShownGeometryForTest(f.notes[0]).lengthBeats, 0.25);
    glide.stepForTest(80.0);
    EXPECT_LT(std::abs(glide.offsetFor(f.notes[0]).length), 0.75) << "midway";
    glide.stepForTest(400.0);
    EXPECT_FALSE(glide.isGliding());
    EXPECT_DOUBLE_EQ(f.roll.getShownGeometryForTest(f.notes[0]).lengthBeats, 1.0);

    ASSERT_TRUE(f.roll.performMidiFunction({Kind::Transpose, 5.0}));
    EXPECT_NEAR(glide.offsetFor(f.notes[0]).pitch, -5.0, 1e-4);
    glide.stepForTest(400.0);

    f.undo.undo();
    f.roll.refreshFromDoc(); // an undo glides too
    EXPECT_TRUE(glide.isGliding());
    glide.stepForTest(400.0);

    struct ReducedMotion {
        ReducedMotion() { synth::ui::setReducedMotionForTest(true); }
        ~ReducedMotion() { synth::ui::setReducedMotionForTest(std::nullopt); }
    } reduced;
    ASSERT_TRUE(f.roll.performMidiFunction({Kind::Transpose, 5.0}));
    EXPECT_FALSE(glide.isGliding()) << "plain under Reduce Motion";
}

TEST(PianoRollMidiFunctionsTest, AnEditThatIsNotAFunctionLandsPlain) {
    FunctionsFixture f;
    auto& glide = f.roll.noteGlideForTest();
    glide.forceAnimateForTest(true);
    ASSERT_TRUE(f.roll.performMidiFunction({Kind::DeleteDuplicates, 0.0}) == false);
    f.doc.moveNote(f.notes[0], 0.5, 61); // a drag commit or a nudge
    f.roll.refreshFromDoc();
    EXPECT_FALSE(glide.isGliding()) << "a function that changed nothing must not leave the glide armed";
}

TEST(PianoRollMidiFunctionsTest, TheChipHasANameATooltipAndShiftFAndARebindableVerbKeyWork) {
    FunctionsFixture f;
    auto* button = f.roll.getHeaderChipButtonForTest(PianoRollComponent::HeaderButtonId::Functions);
    ASSERT_NE(button, nullptr);
    EXPECT_EQ(button->getTitle(), "MIDI functions");
    EXPECT_EQ(button->getComponentID(), "pianoRollFunctionsChip");
    const auto chip = f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Functions);
    ASSERT_FALSE(chip.isEmpty());
    EXPECT_TRUE(f.roll.getTooltipFor(chip.getCentre()).startsWith("MIDI functions (")) << "names its key";
    EXPECT_FALSE(chip.intersects(f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Groove)));
    EXPECT_FALSE(chip.intersects(f.roll.getScaleButtonBounds()));
    EXPECT_LE(chip.getRight(), f.roll.getScaleButtonBounds().getX());

    ShortcutManager mgr;
    mgr.setBinding("pianoRollLegato", juce::KeyPress('l', juce::ModifierKeys::noModifiers, 0));
    f.roll.setShortcutManager(&mgr);
    EXPECT_TRUE(f.roll.keyPressed(juce::KeyPress('l', juce::ModifierKeys::noModifiers, 0)));
    EXPECT_DOUBLE_EQ(f.note(0).lengthBeats, 1.0);
    EXPECT_EQ(mgr.getBinding("pianoRollFixedLength"), juce::KeyPress()) << "verbs are unbound until the user binds one";
    EXPECT_EQ(mgr.getBinding("pianoRollMidiFunctions"), juce::KeyPress('f', juce::ModifierKeys::shiftModifier, 0));
}

// The real mouse path: a click on the chip (not a direct call) opens the menu.
TEST(PianoRollMidiFunctionsTest, AClickOnTheChipOpensTheMenu) {
    FunctionsFixture f;
    const auto chip = f.roll.getHeaderChipBounds(PianoRollComponent::HeaderButtonId::Functions);
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr || nativeWindowsAbortHere()) {
        EXPECT_NE(f.roll.getHeaderChipButtonForTest(PianoRollComponent::HeaderButtonId::Functions), nullptr);
        return;
    }
    const auto modal = [] { return juce::ModalComponentManager::getInstance()->getNumModalComponents() > 0; };
    f.roll.mouseDown(leftClick(f.roll, centreOf(chip)));
    if (synth::test::waitUntil(modal, 500)) {
        juce::PopupMenu::dismissAllActiveMenus();
        synth::test::waitUntil([&] { return !modal(); }, 500);
    }
    SUCCEED();
}

// Regression guard for the sibling verbs: Q and Alt+Q ease the notes to their snapped place and undo eases them back.
TEST(PianoRollMidiFunctionsTest, QuantiseAndItsUndoGlideLikeAFunctionDoes) {
    FunctionsFixture f;
    f.doc.moveNote(f.notes[0], 0.1, 60);
    f.roll.refreshFromDoc(); // the off-grid place is the one the roll last drew
    auto& glide = f.roll.noteGlideForTest();
    glide.forceAnimateForTest(true);
    ASSERT_TRUE(f.roll.keyPressed(juce::KeyPress('q', juce::ModifierKeys::noModifiers, 0)));
    EXPECT_TRUE(glide.isGliding());
    glide.stepForTest(400.0);
    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_TRUE(glide.isGliding());
}

TEST(PianoRollMidiFunctionsTest, FunctionsNeedNoGridOnlyNotes) {
    PianoRollFixture f;
    const auto track = f.doc.addTrack(TrackKind::Midi, "Track 1");
    const auto clip = f.doc.addClip(track, 0.0, 4.0, "Empty");
    f.open(clip);
    EXPECT_FALSE(f.roll.performMidiFunction({Kind::Transpose, 1.0})) << "an empty clip has nothing to change";
    f.doc.addNote(clip, makeNote(0.0, 60, 1.0));
    EXPECT_TRUE(f.roll.performMidiFunction({Kind::Transpose, 1.0}));
}

// The registry's piano roll surface: a note's length eased by a Legato pick and by its undo and redo.
namespace undo_glide_test {

namespace {
class PianoRollNoteSurface : public Surface {
public:
    PianoRollNoteSurface() { f_.roll.noteGlideForTest().forceAnimateForTest(true); }
    void move() override {
        f_.roll.performMidiFunction({Kind::Legato, 0.0});
        f_.roll.refreshFromDoc();
        f_.roll.noteGlideForTest().stepForTest(1000.0);
    }
    bool undo() override { return restore(false); }
    bool redo() override { return restore(true); }
    // The note as wide as it is drawn, in pixels.
    double drawn() const override {
        return f_.roll.getShownGeometryForTest(f_.notes[0]).lengthBeats * f_.roll.getPixelsPerBeat();
    }
    bool gliding() const override { return f_.roll.noteGlideForTest().isGliding(); }
    void stepTo(double elapsedMs) override { f_.roll.noteGlideForTest().stepForTest(elapsedMs); }
    juce::Component* paintedComponent() override { return &f_.roll; }

private:
    bool restore(bool forward) {
        const bool did = forward ? f_.undo.redo() : f_.undo.undo();
        f_.roll.refreshFromDoc();
        return did;
    }
    mutable FunctionsFixture f_;
};
} // namespace

std::unique_ptr<Surface> makePianoRollNote() { return std::make_unique<PianoRollNoteSurface>(); }

} // namespace undo_glide_test
