// The guard that a clip's grid is only a view: a clip using every drum setting measured in steps plays the same events
// at every grid, through save and load, undo and every way a clip or a note is copied. A setting written after a grid
// change takes the new grid, alone.

#include "AppUndoManager.h"
#include "Modules/Envelope/NoteLength.h"
#include "Timeline/TimelineSnapshot.h"
#include "TimelineDocTestHelpers.h"

using synth::DrumStep;
using synth::NoteKind;
using synth::OwnStep;

namespace {

constexpr int kKick = 36, kSnare = 38, kHat = 42, kOpenHat = 46;

struct GridPick {
    const char* name;
    int stepsPerBar; // 0 = `step`
    DrumStep step;
};

const GridPick kGrids[] = {
    {"64", 64, {}},
    {"32", 32, {}},
    {"16", 16, {}},
    {"8", 8, {}},
    {"1/16", 0, {NoteKind::straight, 16}},
    {"1/16T", 0, {NoteKind::triplet, 16}},
    {"1/8T", 0, {NoteKind::triplet, 8}},
    {"1/16D", 0, {NoteKind::dotted, 16}},
    {"1/8D", 0, {NoteKind::dotted, 8}},
};

bool setGrid(TimelineDoc& doc, ClipId clip, const GridPick& grid) {
    return grid.stepsPerBar > 0 ? doc.setClipStepsPerBar(clip, grid.stepsPerBar) : doc.setClipDrumStep(clip, grid.step);
}

std::vector<synth::TimelineSnapshot::NoteEvent> eventsOf(const TimelineDoc& doc, double beatsPerBar) {
    const auto snapshot = synth::TimelineSnapshot::buildFrom(doc, beatsPerBar);
    EXPECT_TRUE(snapshot->selfCheck());
    return {snapshot->notes.begin(), snapshot->notes.end()};
}

// `ids` false leaves out the roll seed, which hashes the note's id: a copy has new ids.
void expectSameEvents(const std::vector<synth::TimelineSnapshot::NoteEvent>& now,
                      const std::vector<synth::TimelineSnapshot::NoteEvent>& before, const juce::String& what,
                      double shift = 0.0, bool ids = true) {
    ASSERT_EQ(now.size(), before.size()) << what;
    for (size_t i = 0; i < now.size(); ++i) {
        EXPECT_NEAR(now[i].startBeat, before[i].startBeat + shift, 1e-12) << what << " event " << i;
        EXPECT_NEAR(now[i].endBeat, before[i].endBeat + shift, 1e-12) << what << " event " << i;
        EXPECT_EQ(now[i].pitch, before[i].pitch) << what << " event " << i;
        EXPECT_EQ(now[i].velocity, before[i].velocity) << what << " event " << i;
        EXPECT_EQ(now[i].cycle, before[i].cycle) << what << " event " << i;
        EXPECT_EQ(now[i].cyclesPerPass, before[i].cyclesPerPass) << what << " event " << i;
        if (ids) {
            EXPECT_EQ(now[i].rollSeed, before[i].rollSeed) << what << " event " << i;
        }
    }
}

// An 8-beat clip written at 32 steps a bar (cells of an eighth of a beat in 4/4) with every setting measured in steps.
struct EverySetting {
    TimelineDoc doc;
    TrackId track = doc.addTrack(TrackKind::Midi, "Drums");
    ClipId clip = doc.addClip(track, 0.0, 8.0, "Beat");
    double cell;
    NoteId nudged, rolled;

    explicit EverySetting(double beatsPerBar = 4.0, bool humanise = true)
        : cell(beatsPerBar / 32.0) {
        EXPECT_TRUE(doc.setClipStepsPerBar(clip, 32));
        rolled = add(0, kKick);
        EXPECT_TRUE(doc.setNoteRepeat(rolled, 2, false));
        EXPECT_TRUE(doc.setNoteRepeat(add(8, kSnare), 1, true));
        EXPECT_TRUE(doc.setNoteRepeat(add(9, kSnare), 3, true));
        nudged = add(12, kKick);
        EXPECT_TRUE(doc.setNoteNudge(nudged, 0.4));
        EXPECT_TRUE(doc.setNoteNudge(add(17, kKick), -0.3));
        for (const int step : {0, 1, 2, 5, 11})
            add(step, kHat);
        add(3, kOpenHat);
        EXPECT_TRUE(doc.setClipSwing(clip, 0.65));
        EXPECT_TRUE(doc.setClipRowLength(clip, kHat, 7));
        EXPECT_TRUE(doc.setClipRowSwing(clip, kOpenHat, 0.75));
        EXPECT_TRUE(doc.setClipRowLength(clip, kOpenHat, 13));
        if (humanise)
            EXPECT_TRUE(doc.setClipHumanise(clip, 0.8));
    }

    NoteId add(int step, int pitch) { return doc.addNote(clip, makeNote(step * cell, pitch, cell * 0.9)); }
    const Clip& c() const { return *doc.getClip(clip); }
};

const Clip::DrumRow& rowOf(const Clip& clip, int pitch) {
    return *std::find_if(clip.drumRows.begin(), clip.drumRows.end(),
                         [pitch](const Clip::DrumRow& r) { return r.pitch == pitch; });
}

} // namespace

TEST(DrumOwnStepTest, EveryGridPlaysTheSameEventsAndBackAgain) {
    for (const double beatsPerBar : {4.0, 3.5}) {
        EverySetting f(beatsPerBar);
        const auto before = eventsOf(f.doc, beatsPerBar);
        ASSERT_GT(before.size(), f.c().notes.size() * 2) << "the repeats, grace hits and short rows all play";
        for (const auto& grid : kGrids) {
            ASSERT_TRUE(setGrid(f.doc, f.clip, grid));
            expectSameEvents(eventsOf(f.doc, beatsPerBar), before, juce::String(grid.name) + " steps");
        }
        ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 32));
        expectSameEvents(eventsOf(f.doc, beatsPerBar), before, "back at 32");
    }
}

TEST(DrumOwnStepTest, SavedAtAnyGridItLoadsPlayingTheSame) {
    EverySetting f;
    const auto before = eventsOf(f.doc, 4.0);
    for (const auto& grid : kGrids) {
        ASSERT_TRUE(setGrid(f.doc, f.clip, grid));
        const auto saved = f.doc.toVar();
        TimelineDoc loaded;
        ASSERT_TRUE(loaded.fromVar(saved)) << grid.name;
        expectSameEvents(eventsOf(loaded, 4.0), before, juce::String("loaded at ") + grid.name);
        EXPECT_EQ(juce::JSON::toString(loaded.toVar()), juce::JSON::toString(saved)) << grid.name;
        EXPECT_TRUE(setGrid(loaded, f.clip, kGrids[2]));
        expectSameEvents(eventsOf(loaded, 4.0), before, "a grid change after the load");
    }
}

// A file from before own steps has only the settings and the grid it was saved with.
TEST(DrumOwnStepTest, AnOldFileKeepsTheGridItWasSavedWith) {
    EverySetting f;
    const auto text = juce::JSON::toString(f.doc.toVar());
    for (const char* key : {"repeatStep", "nudgeStep", "swingStep", "humaniseStep", "lengthStep"})
        EXPECT_FALSE(text.contains(key)) << key << " is written only when it is not the clip's grid";
    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(f.doc.toVar()));
    const auto before = eventsOf(f.doc, 4.0);
    expectSameEvents(eventsOf(loaded, 4.0), before, "old file");
    ASSERT_TRUE(loaded.setClipStepsPerBar(f.clip, 16));
    expectSameEvents(eventsOf(loaded, 4.0), before, "old file at 16");
}

TEST(DrumOwnStepTest, AMalformedStepFailsTheLoad) {
    EverySetting f;
    ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 16));
    const auto text = juce::JSON::toString(f.doc.toVar());
    ASSERT_TRUE(text.contains("\"nudgeStep\": \"32\""));
    for (const char* key : {"nudgeStep", "repeatStep", "swingStep", "humaniseStep", "lengthStep"})
        for (const char* bad : {"\"12\"", "\"032\"", "\"1/4\"", "\"\"", "32", "true"}) {
            const auto broken =
                text.replace("\"" + juce::String(key) + "\": \"32\"", "\"" + juce::String(key) + "\": " + bad);
            ASSERT_NE(broken, text) << key;
            TimelineDoc rejected;
            EXPECT_FALSE(rejected.fromVar(juce::JSON::parse(broken))) << key << " " << bad;
        }
}

TEST(DrumOwnStepTest, UndoAndRedoOfAGridChangeRestoreTheClipAndPlayTheSame) {
    EverySetting f;
    AppUndoManager undo;
    const auto before = eventsOf(f.doc, 4.0);
    const auto saved = juce::JSON::toString(f.doc.toVar());
    ASSERT_TRUE(undo.recordTimelineChange(f.doc, [&] { f.doc.setClipStepsPerBar(f.clip, 16); }));
    ASSERT_TRUE(undo.undo());
    EXPECT_EQ(juce::JSON::toString(f.doc.toVar()), saved);
    expectSameEvents(eventsOf(f.doc, 4.0), before, "undone");
    ASSERT_TRUE(undo.redo());
    EXPECT_EQ(f.c().stepsPerBar, 16);
    expectSameEvents(eventsOf(f.doc, 4.0), before, "redone");
}

TEST(DrumOwnStepTest, ASettingWrittenAfterAGridChangeTakesTheNewGridAlone) {
    EverySetting f;
    const OwnStep fine{32, {}}, coarse{16, {}};
    ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 16));
    ASSERT_TRUE(f.doc.setNoteNudge(f.nudged, 0.4)) << "the same number of a longer step is an edit";
    EXPECT_TRUE(f.doc.getNote(f.nudged)->nudgeStep == coarse);
    ASSERT_TRUE(f.doc.setNoteNudge(f.rolled, 0.1));
    EXPECT_TRUE(f.doc.getNote(f.rolled)->nudgeStep == coarse);
    EXPECT_TRUE(f.doc.getNote(f.rolled)->repeatStep == fine) << "a nudge leaves the hit's repeat alone";
    ASSERT_TRUE(f.doc.setClipRowLength(f.clip, kOpenHat, 13));
    EXPECT_TRUE(rowOf(f.c(), kOpenHat).lengthStep == coarse);
    EXPECT_TRUE(rowOf(f.c(), kOpenHat).swingStep == fine);
    EXPECT_TRUE(rowOf(f.c(), kHat).lengthStep == fine) << "another drum is not touched";
    ASSERT_TRUE(f.doc.setClipHumanise(f.clip, 0.8));
    EXPECT_TRUE(f.c().humaniseStep == coarse);
    EXPECT_TRUE(f.c().swingStep == fine);
}

TEST(DrumOwnStepTest, OnlyASettingInEffectCarriesAStep) {
    EverySetting f;
    ASSERT_TRUE(f.doc.setNoteNudge(f.nudged, 0.0));
    EXPECT_FALSE(f.doc.getNote(f.nudged)->nudgeStep.isSet());
    ASSERT_TRUE(f.doc.setNoteRepeat(f.rolled, 1, false));
    EXPECT_FALSE(f.doc.getNote(f.rolled)->repeatStep.isSet());
    ASSERT_TRUE(f.doc.setClipSwing(f.clip, Clip::kStraightSwing));
    EXPECT_FALSE(f.c().swingStep.isSet());
    ASSERT_TRUE(f.doc.setClipHumanise(f.clip, 0.0));
    EXPECT_FALSE(f.c().humaniseStep.isSet());
    ASSERT_TRUE(f.doc.setClipRowLength(f.clip, kHat, 0));
    EXPECT_EQ(f.c().drumRows.size(), 1u) << "a row with nothing left to say is dropped";
}

// A note that arrives without a step (the AI's edits, an idea, a take) means the grid the clip shows now.
TEST(DrumOwnStepTest, ANoteAddedWithoutAStepTakesTheClipsGrid) {
    EverySetting f;
    ASSERT_TRUE(setGrid(f.doc, f.clip, kGrids[5]));
    auto note = makeNote(4.0, kKick, 0.1);
    note.repeat = 4;
    note.nudge = 0.25;
    const auto id = f.doc.addNote(f.clip, note);
    EXPECT_EQ(f.doc.getNote(id)->repeatStep.name(), "1/16T");
    EXPECT_EQ(f.doc.getNote(id)->nudgeStep.name(), "1/16T");
}

TEST(DrumOwnStepTest, EveryCopyOfAClipPlaysTheSame) {
    EverySetting f(4.0, false); // humanise hashes the note's id, so a copy varies on its own
    const auto before = eventsOf(f.doc, 4.0);
    ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 16));
    const auto copyPlays = [&](ClipId copy, const char* what) {
        ASSERT_TRUE(copy.isValid()) << what;
        const double shift = f.doc.getClip(copy)->startBeat;
        ASSERT_TRUE(f.doc.setClipMuted(f.clip, true));
        ASSERT_TRUE(f.doc.setClipMuted(copy, false));
        expectSameEvents(eventsOf(f.doc, 4.0), before, what, shift, false);
        ASSERT_TRUE(f.doc.removeClip(copy));
        ASSERT_TRUE(f.doc.setClipMuted(f.clip, false));
    };
    copyPlays(f.doc.duplicateClip(f.clip), "duplicate");

    const auto twin = f.doc.duplicateClipLinked(f.clip);
    ASSERT_TRUE(f.doc.setNoteNudge(f.nudged, -0.1)); // an edit goes to both, each step with it
    EXPECT_TRUE(f.doc.getClip(twin)->swingStep == f.c().swingStep);
    ASSERT_EQ(f.doc.getClip(twin)->notes.size(), f.c().notes.size());
    for (size_t i = 0; i < f.c().notes.size(); ++i) {
        EXPECT_TRUE(f.doc.getClip(twin)->notes[i].nudgeStep == f.c().notes[i].nudgeStep) << i;
        EXPECT_TRUE(f.doc.getClip(twin)->notes[i].repeatStep == f.c().notes[i].repeatStep) << i;
    }
    EXPECT_TRUE(f.doc.getClip(twin)->drumRows == f.c().drumRows);
}

TEST(DrumOwnStepTest, SplitKeepsEveryStepAndJoinKeepsTheHitsOwn) {
    EverySetting f;
    ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, 16));
    const auto halves = f.doc.splitClip(f.clip, 1.25);
    ASSERT_TRUE(halves.second.isValid());
    const auto& right = *f.doc.getClip(halves.second);
    const OwnStep fine{32, {}};
    EXPECT_TRUE(right.swingStep == fine);
    EXPECT_TRUE(right.humaniseStep == fine);
    EXPECT_TRUE(right.drumRows == f.c().drumRows);
    ASSERT_TRUE(f.doc.setClipStepsPerBar(halves.second, 64));
    ASSERT_TRUE(f.doc.joinClips(halves.first, halves.second));
    for (const auto& note : f.doc.getClip(halves.first)->notes) {
        if (note.nudge != 0.0) {
            EXPECT_TRUE(note.nudgeStep == fine) << note.startBeat;
        }
        if (note.repeat > 1 || note.flam) {
            EXPECT_TRUE(note.repeatStep == fine) << note.startBeat;
        }
    }
}
