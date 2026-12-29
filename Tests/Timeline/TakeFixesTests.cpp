// Concern: the kept take's fix engine: the take's own tuning, clean up, octave, key and grid, re-fixing a clip that was
// edited by hand, and the ranked keys.
#include "Music/SongKey.h"
#include "Timeline/Melody/TakeFixes.h"
#include "Timeline/Melody/TakeKeys.h"
#include "Timeline/Melody/TakeRefix.h"
#include "Timeline/Melody/TakeTuning.h"
#include "VocaditoCutNotes.h"

#include <cmath>
#include <gtest/gtest.h>

using namespace synth;
using namespace synth::melody;

namespace {

// Half-second notes, 0.1 s apart.
std::vector<CutNote> sung(const std::vector<float>& pitches) {
    std::vector<CutNote> notes;
    for (std::size_t i = 0; i < pitches.size(); ++i)
        notes.push_back({0.6 * (double)i, 0.6 * (double)i + 0.5, pitches[i], -20.0f});
    return notes;
}

std::vector<CutNote> shifted(std::vector<CutNote> notes, float cents) {
    for (auto& note : notes)
        note.midi += cents / 100.0f;
    return notes;
}

std::vector<int> pitchesOf(const std::vector<MelodyNote>& notes) {
    std::vector<int> pitches;
    for (const auto& note : notes)
        pitches.push_back(note.pitch);
    return pitches;
}

MelodyOptions options(MelodyMode mode = MelodyMode::AsSung) {
    MelodyOptions o;
    o.mode = mode;
    o.lengthBeats = 64.0;
    return o;
}

HumTake takeOf(std::vector<CutNote> notes) { return makeHumTake(std::move(notes), options()); }

std::vector<ClipMelodyNote> onClip(const std::vector<MelodyNote>& notes) {
    std::vector<ClipMelodyNote> clip;
    for (const auto& note : notes)
        clip.push_back({note, false});
    return clip;
}

// Every note the refix gives, in time order.
std::vector<MelodyNote> recomputed(const RefixResult& result) {
    auto notes = result.fresh;
    for (const auto& move : result.moves)
        notes.push_back(move.to);
    std::sort(notes.begin(), notes.end(),
              [](const MelodyNote& a, const MelodyNote& b) { return a.startBeat < b.startBeat; });
    return notes;
}

const MusicalScale kCMajor{0, 0xAB5};

} // namespace

// Regression test for FRO3230: a take that is flat or sharp all the way through was rounded note by note.
TEST(TakeTuning, TheSameMelodyShiftedGivesTheSameNotes) {
    const std::vector<int> tune{60, 62, 64, 65, 67, 65, 64, 62};
    const auto clean = sung({60.0f, 62.05f, 63.95f, 65.0f, 67.1f, 64.9f, 64.0f, 62.0f});
    for (int cents = -40; cents <= 40; ++cents)
        EXPECT_EQ(pitchesOf(notesToMelody(shifted(clean, (float)cents), options(MelodyMode::SnapToKey))), tune)
            << cents;
}

TEST(TakeTuning, AsSungRoundsEachNoteOnItsOwn) {
    const auto notes = sung({59.7f, 61.7f, 63.7f, 64.4f});
    EXPECT_EQ(pitchesOf(notesToMelody(notes, options())), (std::vector<int>{60, 62, 64, 64}));
}

// Regression test for FRO3230: the guard above on real singing, centred first so the shift stays inside a half step.
TEST(TakeTuning, ARealSingersTakeShiftedGivesTheSameNotes) {
    auto notes = vocadito::flatSingerNotes();
    const float own = tuningOffset(notes);
    EXPECT_NEAR(own, -0.29f, 0.03f);
    notes = shifted(notes, -100.0f * own);
    const auto snap = options(MelodyMode::SnapToKey);
    const auto expected = pitchesOf(notesToMelody(notes, snap));
    for (int cents = -40; cents <= 40; cents += 5)
        EXPECT_EQ(pitchesOf(notesToMelody(shifted(notes, (float)cents), snap)), expected) << cents;
}

TEST(TakeTuning, AnInTuneTakeIsUnchanged) {
    const auto notes = sung({60.0f, 62.0f, 64.0f, 65.0f, 67.0f});
    EXPECT_FLOAT_EQ(tuningOffset(notes), 0.0f);
    EXPECT_EQ(pitchesOf(notesToMelody(notes, options())), (std::vector<int>{60, 62, 64, 65, 67}));
}

TEST(TakeTuning, ADisagreeingOrShortTakeGetsNoOffset) {
    EXPECT_EQ(tuningOffset(sung({60.0f, 62.25f, 64.5f, 65.75f})), 0.0f);
    EXPECT_EQ(tuningOffset(sung({60.3f, 62.3f, 64.3f})), 0.0f) << "too few notes";
    EXPECT_NEAR(tuningOffset(sung({60.3f, 62.3f, 64.3f, 65.3f})), 0.3f, 1.0e-4f);
}

TEST(TakeTuning, AShortTakeOfScatteredNotesGetsNoOffset) {
    // Each note off on its own by up to 45 cents: they lean one way only as much as chance does.
    const auto notes = sung({59.55f, 62.06f, 63.73f, 65.02f, 67.05f, 65.30f, 64.20f, 62.16f});
    EXPECT_EQ(tuningOffset(notes), 0.0f);
}

// Regression test for FRO3230: snapping went through the nearest semitone first, so 61.3 in C major gave 60.
TEST(TakeTuning, APitchBetweenTwoKeyNotesGoesToTheNearerOne) {
    EXPECT_EQ(nearestKeyPitch(kCMajor, 61.3f), 62);
    EXPECT_EQ(nearestKeyPitch(kCMajor, 60.7f), 60);
    EXPECT_EQ(nearestKeyPitch(kCMajor, 61.0f), 60) << "a tie goes down";
    auto o = options(MelodyMode::SnapToKey);
    o.key = kCMajor;
    EXPECT_EQ(pitchesOf(notesToMelody(sung({61.3f}), o)), (std::vector<int>{62}));
}

TEST(TakeFixes, ConvertIsTheTakesOwnSettings) {
    const auto notes = vocadito::flatSingerNotes();
    for (auto mode : {MelodyMode::AsSung, MelodyMode::SnapToKey}) {
        const auto take = makeHumTake(notes, options(mode));
        const auto a = takeMelody(take);
        const auto b = notesToMelody(notes, options(mode));
        ASSERT_EQ(a.size(), b.size());
        EXPECT_EQ(pitchesOf(a), pitchesOf(b));
        EXPECT_EQ(take.settings.key.has_value(), mode == MelodyMode::SnapToKey);
        EXPECT_DOUBLE_EQ(take.settings.gridAmount, mode == MelodyMode::SnapToKey ? 1.0 : 0.0);
    }
}

TEST(TakeFixes, CleanUpJoinsFragmentsThenDropsStrays) {
    // Two fragments of one note, a stray under 120 ms, then two notes close in time but two semitones apart.
    auto take = takeOf({{0.00, 0.07, 60.0f, -20.0f},
                        {0.10, 0.17, 60.4f, -20.0f},
                        {0.50, 0.60, 64.0f, -20.0f},
                        {1.00, 1.50, 65.0f, -20.0f},
                        {1.52, 2.00, 67.0f, -20.0f}});
    EXPECT_EQ(takeMelody(take).size(), 5u);
    take.settings.cleanUp = true;
    const auto notes = takeMelody(take);
    EXPECT_EQ(pitchesOf(notes), (std::vector<int>{60, 65, 67}));
    EXPECT_NEAR(notes[0].lengthBeats, 0.34, 1.0e-9);
}

TEST(TakeFixes, CleanUpKeepsASungSemitoneStepThatIsALittleNarrow) {
    // E then F, legato, sung 0.75 of a semitone apart; then one long note that wobbles and breaks.
    auto take = takeOf({{1.00, 1.52, 64.08f, -20.0f},
                        {1.50, 2.02, 64.83f, -20.0f},
                        {3.00, 3.50, 67.0f, -20.0f},
                        {3.52, 4.00, 67.3f, -20.0f}});
    take.settings.cleanUp = true;
    EXPECT_EQ(pitchesOf(takeMelody(take)), (std::vector<int>{64, 65, 67}));
}

TEST(TakeFixes, OctaveJumpsFoldBackTowardsTheMedian) {
    auto take = takeOf(sung({60.0f, 62.0f, 76.0f, 64.0f, 50.0f, 69.0f}));
    take.settings.fixOctaves = true;
    EXPECT_EQ(pitchesOf(takeMelody(take)), (std::vector<int>{60, 62, 64, 64, 62, 69}));
}

TEST(TakeFixes, TheGridAmountMovesNotesPartOfTheWay) {
    auto take = takeOf({{0.05, 0.50, 60.0f, -20.0f}});
    take.settings.gridBeats = 0.5;
    const auto startAt = [&](double amount) {
        take.settings.gridAmount = amount;
        return takeMelody(take).at(0).startBeat;
    };
    EXPECT_NEAR(startAt(0.0), 0.1, 1.0e-9);
    EXPECT_NEAR(startAt(0.6), 0.04, 1.0e-9);
    EXPECT_NEAR(startAt(1.0), 0.0, 1.0e-9);
}

TEST(TakeRefix, ChangingBackGivesIdenticalNotes) {
    const auto take = takeOf(vocadito::flatSingerNotes());
    const auto original = takeMelody(take);
    auto snapped = take;
    snapped.settings.key = kCMajor;
    snapped.settings.gridAmount = 1.0;
    const auto there = refixTake(take, snapped.settings, onClip(original));
    EXPECT_EQ(there.skipped, 0);
    EXPECT_TRUE(there.keep.empty());
    const auto back = refixTake(snapped, take.settings, onClip(recomputed(there)));
    const auto again = recomputed(back);
    ASSERT_EQ(again.size(), original.size());
    for (std::size_t i = 0; i < original.size(); ++i) {
        EXPECT_EQ(again[i].pitch, original[i].pitch);
        EXPECT_DOUBLE_EQ(again[i].startBeat, original[i].startBeat);
        EXPECT_DOUBLE_EQ(again[i].lengthBeats, original[i].lengthBeats);
    }
}

TEST(TakeRefix, NotesEditedByHandStayAndAreCounted) {
    const auto take = takeOf(sung({60.0f, 62.0f, 64.0f, 65.0f}));
    auto clip = onClip(takeMelody(take));
    clip[1].note.pitch = 70;  // repitched
    clip[2].touched = true;   // muted, say
    clip.erase(clip.begin()); // deleted
    auto settings = take.settings;
    settings.key = kCMajor;
    const auto result = refixTake(take, settings, clip);
    EXPECT_EQ(result.skipped, 3);
    EXPECT_EQ(result.keep, (std::vector<std::size_t>{0, 1}));
    EXPECT_EQ(pitchesOf(recomputed(result)), (std::vector<int>{65}));
}

TEST(TakeRefix, AVelocitySetByHandIsKeptAndDoesNotHoldTheNoteBack) {
    const auto take = takeOf(sung({60.0f, 61.0f, 64.0f}));
    auto clip = onClip(takeMelody(take));
    clip[1].note.velocity = 33;
    auto settings = take.settings;
    settings.key = kCMajor;
    const auto result = refixTake(take, settings, clip);
    EXPECT_EQ(result.skipped, 0);
    ASSERT_EQ(result.moves.size(), 3u);
    EXPECT_NE(result.moves[1].to.pitch, 61);
    EXPECT_EQ(result.moves[1].to.velocity, 33);
    EXPECT_EQ(result.moves[0].to.velocity, clip[0].note.velocity);
}

// A fixed note is still the same note on the clip, so it can glide to its new place.
TEST(TakeRefix, NotesKeepTheirPlaceInTheClipAndOnlyCleanedOnesGo) {
    // The second note is split in two by a 20 ms gap; the last is a stray.
    const auto take = takeOf(
        {{0.0, 0.5, 60.0f, -20.0f}, {0.6, 0.9, 62.0f, -20.0f}, {0.92, 1.2, 62.1f, -20.0f}, {1.4, 1.45, 70.0f, -20.0f}});
    auto settings = take.settings;
    settings.cleanUp = true;
    const auto cleaned = refixTake(take, settings, onClip(takeMelody(take)));
    ASSERT_EQ(cleaned.moves.size(), 2u);
    EXPECT_EQ(cleaned.moves[0].clip, 0u);
    EXPECT_EQ(cleaned.moves[1].clip, 1u);
    EXPECT_NEAR(cleaned.moves[1].to.lengthBeats, 1.2, 1.0e-6);
    EXPECT_EQ(cleaned.gone, (std::vector<std::size_t>{2, 3}));
    EXPECT_TRUE(cleaned.fresh.empty());

    auto after = take;
    after.settings = settings;
    const auto back = refixTake(after, take.settings, onClip(recomputed(cleaned)));
    EXPECT_EQ(back.moves.size(), 2u);
    EXPECT_EQ(back.fresh.size(), 2u);
}

TEST(TakeRefix, RestoringGivesUpHandEditsToo) {
    const auto take = takeOf(sung({60.0f, 62.0f, 64.0f, 65.0f}));
    const auto original = takeMelody(take);
    auto clip = onClip(original);
    clip[1].note.pitch = 70;                       // repitched: the same note goes back
    clip[2].touched = true;                        // muted: replaced by a plain one
    clip.erase(clip.begin());                      // deleted: comes back
    clip.push_back({{20.0, 1.0, 50, 100}, false}); // drawn by hand: goes
    const auto result = restoreTake(take, take.settings, clip);
    EXPECT_TRUE(result.keep.empty());
    EXPECT_EQ(result.skipped, 0);
    EXPECT_EQ(result.gone, (std::vector<std::size_t>{1, 3}));
    EXPECT_EQ(pitchesOf(recomputed(result)), pitchesOf(original));
    ASSERT_EQ(result.moves.size(), 2u);
}

// Regression test for FRO3333: a kept take's notes stay on their beats when a fix places them again.
TEST(TakeFixes, ATakeKeepsATempoThatChangedUnderTheAudio) {
    auto o = options();
    // 120 bpm for two beats, then 60 bpm.
    o.beatAtSeconds = [](double seconds) { return seconds <= 1.0 ? 2.0 * seconds : 2.0 + (seconds - 1.0); };
    const auto take = makeHumTake({{2.0, 3.0, 60.0f, -20.0f}}, o);
    auto onTheGrid = take;
    onTheGrid.settings.gridAmount = 1.0;
    for (const auto& placed : {takeMelody(take), takeMelody(onTheGrid)}) {
        ASSERT_EQ(placed.size(), 1u);
        EXPECT_DOUBLE_EQ(placed[0].startBeat, 3.0);
        EXPECT_DOUBLE_EQ(placed[0].lengthBeats, 1.0);
    }
}

TEST(TakeFixes, ATempoMapsRoundingNeverStoresANegativeTime) {
    auto o = options();
    o.beatAtSeconds = [](double seconds) { return 2.0 * seconds - 1.0e-12; };
    EXPECT_GE(makeHumTake({{0.0, 1.0, 60.0f, -20.0f}}, o).notes.at(0).startSec, 0.0);
}

namespace {

// A take whose tempo varied: a beat a second where the take is placed at 0.5 s a beat, so kept note times are half what
// was heard.
HumTake takeUnderATempoChange(std::vector<CutNote> notes) {
    auto o = options();
    o.beatAtSeconds = [](double seconds) { return seconds; };
    auto take = makeHumTake(std::move(notes), o);
    take.settings.cleanUp = true;
    return take;
}

} // namespace

TEST(TakeFixes, CleanUpUnderATempoChangeDropsOnlyWhatWasHeardShort) {
    const auto take = takeUnderATempoChange({{0.0, 0.5, 60.0f, -20.0f}, {1.0, 1.2, 65.0f, -20.0f}});
    EXPECT_EQ(placeTake(take).size(), 2u) << "0.2 s is no stray, whatever its share of a beat";
}

TEST(TakeFixes, CleanUpUnderATempoChangeJoinsOnlyWhatWasHeardClose) {
    const auto take = takeUnderATempoChange({{0.0, 0.5, 60.0f, -20.0f}, {0.6, 1.1, 60.0f, -20.0f}});
    EXPECT_EQ(placeTake(take).size(), 2u) << "0.1 s apart is two notes";
}

TEST(TakeFixes, JoinedFragmentsUnderATempoChangeEndWhereTheLastWasHeard) {
    // The third note is 0.02 s after the joined pair and, being short, only counts as part of it.
    const auto take =
        takeUnderATempoChange({{0.0, 0.2, 60.0f, -20.0f}, {0.22, 0.6, 60.0f, -20.0f}, {0.62, 0.7, 60.0f, -20.0f}});
    EXPECT_EQ(placeTake(take).size(), 1u);
}

TEST(TakeKeys, RanksKeysWithHowManyNotesFit) {
    const auto notes = sung({60.0f, 62.0f, 64.0f, 65.0f, 67.0f, 69.0f, 71.0f, 72.0f, 61.0f, 60.0f});
    const auto keys = rankTakeKeys(notes);
    ASSERT_GT(keys.size(), 2u);
    EXPECT_EQ(keys[0].key.mask, detectHumKey(notes).mask);
    EXPECT_EQ(keys[0].key.rootPitchClass, detectHumKey(notes).rootPitchClass);
    EXPECT_EQ(keys[0].fitting, 9);
    EXPECT_EQ(keys[0].total, 10);
    std::vector<std::vector<bool>> seen;
    for (const auto& ranked : keys) {
        std::vector<bool> pitches;
        for (int pitch = 0; pitch < 12; ++pitch)
            pitches.push_back(nearestKeyPitch(ranked.key, (float)(60 + pitch)) == 60 + pitch);
        EXPECT_EQ(std::count(seen.begin(), seen.end(), pitches), 0) << "keys with the same notes are listed once";
        seen.push_back(pitches);
    }
    EXPECT_TRUE(rankTakeKeys({}).empty());
}
