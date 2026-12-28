// Concern: what each clip fix plans and writes: on a clip that keeps its hummed take, and on any other MIDI clip.
#include "MessyHum.h"
#include "Timeline/ClipFixes.h"
#include "Timeline/Melody/TakeFixes.h"
#include "Timeline/Melody/TakeKeys.h"

#include <gtest/gtest.h>

using namespace synth;
using namespace synth::clipfix;

namespace {

const MusicalScale kAMinor = test::kAMinor;
const MusicalScale kDMajor{2, 0xAB5};

struct FixDoc {
    TimelineDoc doc;
    TrackId track = doc.addTrack(TrackKind::Midi, "Hum");
    ClipId id = doc.addClip(track, 0.0, 8.0, "Melody");
    Context context{kAMinor, {}, 1.0};

    void convert(const melody::HumTake& take) {
        for (const auto& note : melody::takeMelody(take))
            add(note.startBeat, note.lengthBeats, note.pitch, note.velocity);
        doc.setClipHumTake(id, std::make_shared<const melody::HumTake>(take));
    }
    void add(double start, double length, int pitch, int velocity = 100) {
        MidiNote note;
        note.startBeat = start;
        note.lengthBeats = length;
        note.pitch = pitch;
        note.velocity = velocity;
        note.channel = 1;
        ASSERT_TRUE(doc.addNote(id, note).isValid());
    }
    const Clip& clip() const { return *doc.getClip(id); }
    Plan planned(const Fixes& fixes) const { return plan(clip(), fixes, context); }
    bool use(const Fixes& fixes) { return apply(doc, id, planned(fixes)); }
    std::vector<int> pitches() const {
        std::vector<int> result;
        for (const auto& note : clip().notes)
            result.push_back(note.pitch);
        return result;
    }
    std::vector<double> starts() const {
        std::vector<double> result;
        for (const auto& note : clip().notes)
            result.push_back(note.startBeat);
        return result;
    }
};

} // namespace

TEST(ClipFixes, EveryFixOnAHumCountsWhatItWouldChange) {
    FixDoc t;
    t.convert(test::messyHum());
    EXPECT_EQ(t.planned(kCleanUp).count(), 1);
    EXPECT_EQ(t.planned(kOctaves).count(), 1);
    EXPECT_EQ(t.planned(kKey).count(), 2); // the B flat and the stray F sharp
    ASSERT_TRUE(t.use(kCleanUp));
    EXPECT_EQ(t.clip().notes.size(), 9u);
    EXPECT_EQ(t.planned(kKey).count(), 1) << "counts are worked out again after each fix";
    EXPECT_TRUE(t.planned(kCleanUp).empty());
}

TEST(ClipFixes, TheOrderFixesAreUsedInDoesNotMatter) {
    FixDoc a, b, c;
    for (auto* t : {&a, &b, &c})
        t->convert(test::messyHum());
    for (const auto& fix : {kCleanUp, kOctaves, kKey, kGrid})
        a.use(fix);
    for (const auto& fix : {kGrid, kKey, kOctaves, kCleanUp})
        b.use(fix);
    c.use(kAll);
    EXPECT_EQ(a.pitches(), b.pitches());
    EXPECT_EQ(a.starts(), b.starts());
    EXPECT_EQ(a.pitches(), c.pitches());
    EXPECT_EQ(a.starts(), c.starts());
}

TEST(ClipFixes, FixedNotesStayTheSameNotes) {
    FixDoc t;
    t.convert(test::messyHum());
    std::vector<NoteId> before, after;
    for (const auto& note : t.clip().notes)
        before.push_back(note.id);
    t.use(kGrid);
    t.use(kKey);
    for (const auto& note : t.clip().notes)
        after.push_back(note.id);
    EXPECT_EQ(before, after);
}

TEST(ClipFixes, ThePlanIsWhatThePressWrites) {
    for (const auto& fix : {kCleanUp, kOctaves, kKey, kGrid, kAll}) {
        FixDoc t;
        t.convert(test::messyHum());
        const auto planned = t.planned(fix);
        ASSERT_TRUE(apply(t.doc, t.id, planned));
        for (const auto& change : planned.changes) {
            const auto* note = t.doc.getNote(change.id);
            ASSERT_EQ(note == nullptr, change.remove);
            if (note != nullptr) {
                EXPECT_DOUBLE_EQ(note->startBeat, change.startBeat);
                EXPECT_DOUBLE_EQ(note->lengthBeats, change.lengthBeats);
                EXPECT_EQ(note->pitch, change.pitch);
            }
        }
        EXPECT_TRUE(t.planned(fix).empty()) << "a used fix has nothing left to do";
    }
}

TEST(ClipFixes, KeyAThenBThenAGivesTheSameNotes) {
    FixDoc t;
    t.convert(test::messyHum());
    t.use(kKey);
    const auto first = t.pitches();
    t.context.key = kDMajor;
    t.use(kKey);
    EXPECT_NE(t.pitches(), first);
    t.context.key = kAMinor;
    t.use(kKey);
    EXPECT_EQ(t.pitches(), first);
}

TEST(ClipFixes, AnAmountMovesNotesPartOfTheWay) {
    FixDoc t;
    t.convert(test::messyHum());
    t.context.gridAmount = 0.6;
    t.use(kGrid);
    EXPECT_NEAR(t.starts()[0], 0.06 * 0.4, 1.0e-9);
    t.context.gridAmount = 1.0;
    t.use(kGrid);
    EXPECT_NEAR(t.starts()[0], 0.0, 1.0e-9);
    EXPECT_DOUBLE_EQ(t.clip().humTake->settings.gridBeats, 0.5);
}

TEST(ClipFixes, HandEditedNotesAreLeftAloneAndCountedAndOriginalTakesThemBack) {
    FixDoc t;
    t.convert(test::messyHum());
    const auto sung = t.pitches();
    const auto edited = t.clip().notes[1].id;
    t.doc.moveNote(edited, t.clip().notes[1].startBeat, 61);
    const auto planned = t.planned(kKey);
    EXPECT_EQ(planned.skipped, 1);
    apply(t.doc, t.id, planned);
    EXPECT_EQ(t.doc.getNote(edited)->pitch, 61);

    t.use(kAll);
    ASSERT_TRUE(apply(t.doc, t.id, planOriginal(t.clip())));
    EXPECT_EQ(t.pitches(), sung);
    EXPECT_TRUE(planOriginal(t.clip()).empty());
    EXPECT_FALSE(t.clip().humTake->settings.key.has_value());
}

TEST(ClipFixes, ASnappedConversionOnlyOffersFunctions) {
    auto take = test::messyHum();
    take.settings.key = kAMinor;
    take.settings.gridAmount = 1.0;
    FixDoc t;
    t.convert(take);
    EXPECT_TRUE(t.planned(kKey).empty());
    EXPECT_TRUE(t.planned(kGrid).empty());
    EXPECT_FALSE(t.planned(kCleanUp).empty());
    EXPECT_FALSE(planOriginal(t.clip()).empty()) << "original is as sung, not as first converted";
}

TEST(ClipFixes, NoKeyKeepsThePitches) {
    FixDoc t;
    t.context.key.reset();
    t.convert(test::messyHum());
    EXPECT_TRUE(t.planned(kKey).empty());
}

TEST(ClipFixes, LinkedClipsChangeTogether) {
    FixDoc t;
    t.convert(test::messyHum());
    const auto twin = t.doc.duplicateClipLinked(t.id);
    ASSERT_TRUE(twin.isValid());
    t.use(kAll);
    const auto* other = t.doc.getClip(twin);
    ASSERT_EQ(other->notes.size(), t.clip().notes.size());
    for (std::size_t i = 0; i < other->notes.size(); ++i)
        EXPECT_EQ(other->notes[i].pitch, t.clip().notes[i].pitch);
    EXPECT_TRUE(melody::sameTake(other->humTake, t.clip().humTake));
}

TEST(ClipFixes, ChordsKeepEveryNoteAndAreNeverOctaveSlips) {
    FixDoc t;
    for (const double beat : {0.02, 1.03, 2.01, 2.98})
        for (const int pitch : {33, 57, 60, 64, 81})
            t.add(beat, 0.9, pitch);
    EXPECT_FALSE(isMelody(t.clip()));
    EXPECT_TRUE(t.planned(kOctaves).empty());
    EXPECT_TRUE(t.planned(kCleanUp).empty());
    t.use(kAll);
    EXPECT_EQ(t.clip().notes.size(), 20u);
    EXPECT_DOUBLE_EQ(t.clip().notes.front().startBeat, 0.0);
    EXPECT_DOUBLE_EQ(t.clip().notes.back().startBeat, 3.0);
}

TEST(ClipFixes, FastNotesAndOctaveBassLinesArePlayedOnPurpose) {
    FixDoc t;
    for (int i = 0; i < 32; ++i)
        t.add(i * 0.125, 0.12, i % 2 == 0 ? 33 : 45);
    EXPECT_TRUE(t.planned(kCleanUp).empty());
    EXPECT_TRUE(t.planned(kOctaves).empty());
    FixDoc repeated;
    for (int i = 0; i < 8; ++i)
        repeated.add(i * 0.25, 0.25, 40);
    EXPECT_TRUE(repeated.planned(kCleanUp).empty()) << "repeated notes are not joined";
}

TEST(ClipFixes, AnotherClipIsCleanedAsItsNotesAre) {
    FixDoc t;
    t.add(0.0, 0.9, 57);
    t.add(0.95, 0.05, 57); // a piece of the first note
    t.add(1.0, 0.9, 60);
    t.add(2.0, 0.05, 66); // a stray
    t.add(2.5, 0.9, 76);  // an octave up
    t.add(3.5, 0.9, 62);
    t.add(4.5, 0.9, 59);
    EXPECT_EQ(t.planned(kOctaves).count(), 1);
    ASSERT_TRUE(t.use(kCleanUp));
    EXPECT_EQ(t.pitches(), (std::vector<int>{57, 60, 76, 62, 59}));
    EXPECT_NEAR(t.clip().notes[0].lengthBeats, 1.0, 1.0e-9);
}

TEST(ClipFixes, TheGridIsTheCoarsestThatKeepsTheRhythm) {
    const auto gridOf = [](const std::vector<double>& starts) {
        FixDoc t;
        for (const double start : starts)
            t.add(start, 0.1, 60);
        return suitedGrid(t.clip());
    };
    EXPECT_DOUBLE_EQ(gridOf({0.05, 1.06, 1.97, 3.1}), 1.0);
    EXPECT_DOUBLE_EQ(gridOf({0.05, 1.06, 1.55, 1.97, 3.1}), 0.5);
    EXPECT_DOUBLE_EQ(gridOf({0.02, 0.27, 0.51, 0.74, 1.0}), 0.25);
    EXPECT_DOUBLE_EQ(gridOf({0.02, 0.2, 0.4}), 0.25) << "nothing suits, so the finest";
    FixDoc hum;
    hum.convert(test::messyHum());
    EXPECT_DOUBLE_EQ(suitedGrid(hum.clip()), 0.5);
}

TEST(ClipFixes, StraysAreLeftOutOfTheKeyCount) {
    FixDoc t;
    t.convert(test::messyHum());
    const auto keys = melody::rankTakeKeys(notesForKeys(t.clip(), t.context));
    ASSERT_FALSE(keys.empty());
    EXPECT_EQ(keys[0].total, 9);
}
