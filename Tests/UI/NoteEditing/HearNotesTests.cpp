// "Hear notes while editing": every note-editing gesture in every note editor sounds its note, none does with the
// toggle off, and every note-on gets its note-off. A new note editor or gesture adds its rows here.

#include "../PianoRoll/PianoRollTestHelpers.h"
#include "NoteGestures.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/Layout/HearNotes.h"

namespace {

using note_gestures::Gesture;
using note_gestures::Heard;

// ---- Piano roll ---------------------------------------------------------------------------------------------------
struct RollRig {
    PianoRollFixture f;
    ClipId clip;
    NoteId note;
    Heard heard;

    explicit RollRig(bool hear) {
        const auto track = f.doc.addTrack(TrackKind::Midi, "Track 1");
        clip = f.doc.addClip(track, 0.0, 8.0, "Clip");
        note = f.doc.addNote(clip, makeNote(1.0, 64, 1.0));
        setSnap(f, TimelineViewState::Snap::Quarter);
        f.open(clip);
        f.roll.onAuditionNote = [this](int, float, bool on) { ++(on ? heard.ons : heard.offs); };
        f.roll.getHearNotes().button().setToggleState(hear, juce::dontSendNotification);
    }
    juce::Point<float> empty() { return pointAt(f.roll, 4.2, 62); }
    juce::Point<float> onNote() { return centreOf(f.roll.getNoteRect(note)); }
    void select() {
        f.roll.mouseDown(leftClick(f.roll, onNote()));
        f.roll.mouseUp(leftClick(f.roll, onNote()));
    }
    void key(int code, int mods = 0) { f.roll.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }
    // The gesture under test starts counting here, and a timed release is run out before the count is read.
    template <class Fn>
    Heard measure(Fn&& act) {
        f.roll.getHearNotes().flushReleaseForTest();
        heard = {};
        act();
        f.roll.getHearNotes().flushReleaseForTest();
        return heard;
    }
};

template <class Fn>
Gesture roll(const char* name, bool selectFirst, Fn act) {
    return {name, [selectFirst, act](bool hear) {
                RollRig r(hear);
                if (selectFirst)
                    r.select();
                const auto before = r.f.doc.getClip(r.clip)->notes;
                const auto result = r.measure([&] { act(r); });
                const auto& after = r.f.doc.getClip(r.clip)->notes;
                bool changed = after.size() != before.size();
                for (size_t i = 0; !changed && i < after.size(); ++i)
                    changed = after[i].pitch != before[i].pitch || after[i].startBeat != before[i].startBeat;
                EXPECT_TRUE(changed) << "the gesture must really edit the clip";
                return result;
            }};
}

// ---- Drum machine -------------------------------------------------------------------------------------------------
struct DrumRig {
    TimelineDoc doc;
    AppUndoManager undo;
    synth::ui::DrumMachineComponent grid;
    ClipId clip;
    Heard heard;

    explicit DrumRig(bool hear) {
        const auto track = doc.addTrack(TrackKind::Midi, "Drums");
        clip = doc.addClip(track, 0.0, 8.0, "Beat 1");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 320);
        grid.onAuditionNote = [this](int, float, bool on) { ++(on ? heard.ons : heard.offs); };
        grid.getHearNotes().button().setToggleState(hear, juce::dontSendNotification);
        grid.openClip(clip);
    }
    juce::Point<float> cell(int step) { return centreOf(grid.cellBounds(grid.rowOfPitch(38), step)); }
};

template <class Fn>
Gesture drum(const char* name, Fn act) {
    return {name, [act](bool hear) {
                DrumRig r(hear);
                act(r);
                EXPECT_FALSE(r.doc.getClip(r.clip)->notes.empty()) << "the gesture must really edit the clip";
                return r.heard;
            }};
}

// Considered and left out, with the reason:
//   - keys column (piano roll): a deliberate key press, not an edit, so it is never gated (its own test below);
//   - drum machine "move": hits are not draggable (a press adds or removes one, a drag paints);
//   - drum row labels and Ideas take preview: deliberate listening, not editing;
//   - step grid keys column: it has none.
std::vector<Gesture> everyNoteEditingGesture() {
    const int shift = juce::ModifierKeys::shiftModifier;
    std::vector<Gesture> all{
        roll("piano roll: double-click adds", false,
             [](RollRig& r) {
                 const auto e = leftClick(r.f.roll, r.empty());
                 r.f.roll.mouseDown(e);
                 r.f.roll.mouseUp(e);
                 r.f.roll.mouseDown(e);
                 r.f.roll.mouseDoubleClick(e);
                 r.f.roll.mouseUp(e);
             }),
        roll("piano roll: draw tool adds", false,
             [](RollRig& r) {
                 r.f.roll.setActiveTool(EditTool::Draw);
                 r.f.roll.mouseDown(leftClick(r.f.roll, r.empty()));
                 r.f.roll.mouseUp(leftClick(r.f.roll, r.empty()));
             }),
        roll("piano roll: drag moves", false,
             [](RollRig& r) {
                 const auto from = r.onNote();
                 const auto to = from.translated(0.0f, -20.0f);
                 r.f.roll.mouseDown(leftClick(r.f.roll, from));
                 r.f.roll.mouseDrag(leftDrag(r.f.roll, to, from));
                 r.f.roll.mouseUp(leftDrag(r.f.roll, to, from));
             }),
        roll("piano roll: Up transposes", true, [](RollRig& r) { r.key(juce::KeyPress::upKey); }),
        roll("piano roll: Shift+Up transposes an octave", true,
             [shift](RollRig& r) { r.key(juce::KeyPress::upKey, shift); }),
        roll("piano roll: Right nudges", true, [](RollRig& r) { r.key(juce::KeyPress::rightKey); }),
        roll("piano roll: duplicate adds", true, [](RollRig& r) { r.f.roll.duplicateSelectedNotes(); }),
        drum("drum machine: click adds",
             [](DrumRig& r) {
                 r.grid.mouseDown(leftClick(r.grid, r.cell(4)));
                 r.grid.mouseUp(leftClick(r.grid, r.cell(4)));
             }),
        drum("drum machine: stroke adds",
             [](DrumRig& r) {
                 r.grid.mouseDown(leftClick(r.grid, r.cell(4)));
                 r.grid.mouseDrag(leftDrag(r.grid, r.cell(7), r.cell(4)));
                 r.grid.mouseUp(leftDrag(r.grid, r.cell(7), r.cell(4)));
             }),
        drum("drum machine: Return adds",
             [](DrumRig& r) { r.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)); }),
    };
    for (auto& gesture : note_gestures::stepGridGestures())
        all.push_back(std::move(gesture));
    return all;
}

} // namespace

TEST(HearNotesTest, EveryNoteEditingGestureInEveryEditorSoundsAndReleasesItsNote) {
    for (const auto& gesture : everyNoteEditingGesture()) {
        SCOPED_TRACE(gesture.name);
        const auto heard = gesture.run(true);
        EXPECT_GE(heard.ons, 1) << "an edit must be heard";
        EXPECT_EQ(heard.offs, heard.ons) << "every note-on gets its note-off";
    }
}

TEST(HearNotesTest, WithTheToggleOffNoNoteEditingGestureSounds) {
    for (const auto& gesture : everyNoteEditingGesture()) {
        SCOPED_TRACE(gesture.name);
        EXPECT_EQ(gesture.run(false).ons, 0);
    }
}

TEST(HearNotesTest, TheKeysColumnStillPlaysWithTheToggleOffBecauseItEditsNothing) {
    RollRig r(false);
    const auto key = juce::Point<float>(10.0f, (float)r.f.roll.yForPitch(60) + 5.0f);
    r.f.roll.mouseDown(leftClick(r.f.roll, key));
    r.f.roll.mouseUp(leftClick(r.f.roll, key));
    EXPECT_EQ(r.heard.ons, 1);
    EXPECT_EQ(r.heard.offs, 1);
}

TEST(HearNotesTest, TheSettingIsOnByDefaultSurvivesAReopenAndEveryTogglesShowsIt) {
    juce::TemporaryFile temp(".settings");
    juce::PropertiesFile::Options options;
    options.applicationName = "HearNotesTest";
    options.folderName = temp.getFile().getFullPathName() + ".dir";
    options.filenameSuffix = ".settings";
    options.osxLibrarySubFolder = "Application Support";
    juce::ApplicationProperties props;
    props.setStorageParameters(options);
    props.getUserSettings()->clear();

    synth::ui::HearNotes roll("a"), drum("b");
    roll.setSettings(&props);
    drum.setSettings(&props);
    EXPECT_TRUE(roll.isOn());
    EXPECT_TRUE(roll.button().getToggleState());

    roll.button().setToggleState(false, juce::dontSendNotification);
    roll.button().onClick();
    EXPECT_FALSE(drum.isOn()) << "one setting for every editor";
    props.getUserSettings()->dispatchPendingMessages();
    EXPECT_FALSE(drum.button().getToggleState());

    // closeFiles() deletes the settings file the toggles listen to: detach them first, or their destructors
    // remove a listener from freed memory (a read access violation on Windows).
    roll.setSettings(nullptr);
    drum.setSettings(nullptr);
    props.closeFiles();
    juce::ApplicationProperties reopened;
    reopened.setStorageParameters(options);
    EXPECT_FALSE(synth::ui::hearNotesEnabledIn(reopened.getUserSettings()));
    reopened.getUserSettings()->getFile().deleteFile();
}

TEST(HearNotesTest, TheToggleIsAccessibleInEveryEditorsTabOrder) {
    RollRig r(true);
    DrumRig d(true);
    for (auto* button : {&r.f.roll.getHearNotes().button(), &d.grid.getHearNotes().button()}) {
        EXPECT_TRUE(button->isVisible());
        EXPECT_FALSE(button->getBounds().isEmpty());
        EXPECT_TRUE(button->getWantsKeyboardFocus());
        EXPECT_EQ(button->getTitle(), "Hear notes while editing");
        EXPECT_TRUE(button->getTooltip().startsWith("Hear notes while editing"));
        EXPECT_LE(button->getTooltip().length(), 90);
    }
}
