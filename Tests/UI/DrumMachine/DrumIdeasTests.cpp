// The drum machine's ideas as pure functions: a starter per style, variations that keep the groove, and a randomized
// pattern that can keep the kick and snare. No component, no document.

#include "UI/DrumMachine/DrumIdeas.h"
#include <gtest/gtest.h>
#include <set>

namespace {

const synth::DrumCellGrid kSixteenthCells(4.0, 0.25);

using namespace synth::ui::drumideas;

Grid fourBars() { return {16.0, 4.0, 0.25}; }

bool hasNote(const std::vector<synth::MidiNote>& notes, double start, int pitch) {
    return std::any_of(notes.begin(), notes.end(),
                       [&](const auto& n) { return n.pitch == pitch && std::abs(n.startBeat - start) < 1.0e-6; });
}

double meanChanges(const std::vector<synth::MidiNote>& base, double amount) {
    double total = 0.0;
    for (int seed = 1; seed <= 40; ++seed)
        total += static_cast<double>(vary(base, fourBars(), amount, seed).changed.size());
    return total / 40.0;
}

} // namespace

TEST(DrumIdeasStarterTest, EveryStyleFillsTheClipOnTheDefaultRowsAndRepeatsPerBar) {
    const std::set<int> rows{36, 37, 38, 39, 42, 45, 46, 49, 56};
    for (int i = 0; i < kStyleCount; ++i) {
        const auto style = styleAt(i);
        const auto oneBar = starter(style, {4.0, 4.0, 0.25});
        const auto fourBarsOfIt = starter(style, fourBars());
        EXPECT_FALSE(oneBar.empty()) << styleName(style).toStdString();
        EXPECT_EQ(fourBarsOfIt.size(), oneBar.size() * 4) << styleName(style).toStdString() << " repeats once per bar";
        for (const auto& note : fourBarsOfIt) {
            EXPECT_TRUE(rows.count(note.pitch) > 0) << styleName(style).toStdString() << " pitch " << note.pitch;
            EXPECT_GE(note.velocity, 1);
            EXPECT_LE(note.velocity, 127);
            EXPECT_GE(note.startBeat, 0.0);
            EXPECT_LT(note.startBeat, 16.0);
        }
        EXPECT_TRUE(hasNote(oneBar, 0.0, 36)) << styleName(style).toStdString() << " starts on a kick";
        EXPECT_TRUE(std::is_sorted(oneBar.begin(), oneBar.end(),
                                   [](const auto& a, const auto& b) { return a.startBeat < b.startBeat; }));
    }
}

TEST(DrumIdeasStarterTest, IsDeterministicAndACutOffPartialBarKeepsNothingPastTheEnd) {
    EXPECT_EQ(starter(Style::House, fourBars()).size(), starter(Style::House, fourBars()).size());
    const auto cut = starter(Style::Rock, {6.0, 4.0, 0.25});
    for (const auto& note : cut)
        EXPECT_LT(note.startBeat, 6.0);
    EXPECT_GT(cut.size(), starter(Style::Rock, {4.0, 4.0, 0.25}).size());
}

TEST(DrumIdeasStarterTest, TrapNeedsThirtyTwoStepsAndRollsItsHats) {
    EXPECT_EQ(requiredStepsPerBar(Style::Trap), 32);
    EXPECT_EQ(requiredStepsPerBar(Style::House), 16);
    const auto trap = starter(Style::Trap, {4.0, 4.0, 0.125});
    EXPECT_TRUE(hasNote(trap, 14.5 * 0.25, 42)) << "a hat roll lands on a thirty-second";
}

TEST(DrumIdeasVaryTest, SubtleAndMediumVariationsKeepTheFirstBeatKickAndTheBackbeats) {
    const auto base = starter(Style::Rock, fourBars());
    for (const double amount : {0.0, 0.2, 0.5, 0.9})
        for (int seed = 1; seed <= 25; ++seed) {
            const auto out = vary(base, fourBars(), amount, seed).notes;
            for (int bar = 0; bar < 4; ++bar) {
                EXPECT_TRUE(hasNote(out, bar * 4.0, 36)) << "amount " << amount << " seed " << seed;
                EXPECT_TRUE(hasNote(out, bar * 4.0 + 1.0, 38)) << "amount " << amount << " seed " << seed;
                EXPECT_TRUE(hasNote(out, bar * 4.0 + 3.0, 38)) << "amount " << amount << " seed " << seed;
            }
        }
}

TEST(DrumIdeasVaryTest, WildMayBreakTheGrooveToo) {
    const auto base = starter(Style::Rock, fourBars());
    bool broke = false;
    for (int seed = 1; seed <= 60 && !broke; ++seed) {
        const auto out = vary(base, fourBars(), 1.0, seed).notes;
        for (int bar = 0; bar < 4; ++bar)
            broke = broke || !hasNote(out, bar * 4.0, 36) || !hasNote(out, bar * 4.0 + 1.0, 38) ||
                    !hasNote(out, bar * 4.0 + 3.0, 38);
    }
    EXPECT_TRUE(broke);
}

TEST(DrumIdeasVaryTest, TheNumberOfChangesGrowsWithTheAmount) {
    const auto base = starter(Style::Funk, fourBars());
    const double subtle = meanChanges(base, 0.1);
    const double medium = meanChanges(base, 0.5);
    const double wild = meanChanges(base, 1.0);
    EXPECT_GT(subtle, 0.0);
    EXPECT_LT(subtle, medium);
    EXPECT_LT(medium, wild);
}

TEST(DrumIdeasVaryTest, TheSameSeedGivesTheSameTakeAndAnotherSeedAnotherOne) {
    const auto base = starter(Style::HipHop, fourBars());
    const auto a = vary(base, fourBars(), 0.5, 7);
    const auto b = vary(base, fourBars(), 0.5, 7);
    ASSERT_EQ(a.notes.size(), b.notes.size());
    for (size_t i = 0; i < a.notes.size(); ++i) {
        EXPECT_EQ(a.notes[i].startBeat, b.notes[i].startBeat);
        EXPECT_EQ(a.notes[i].pitch, b.notes[i].pitch);
        EXPECT_EQ(a.notes[i].velocity, b.notes[i].velocity);
    }
    EXPECT_EQ(a.changed, b.changed);
    EXPECT_NE(a.changed, vary(base, fourBars(), 0.5, 8).changed);
}

TEST(DrumIdeasVaryTest, TheChangedCellsAreExactlyTheCellsThatDiffer) {
    const auto base = starter(Style::House, fourBars());
    const auto result = vary(base, fourBars(), 0.4, 3);
    EXPECT_EQ(result.changed, changedCells(base, result.notes, kSixteenthCells));
    EXPECT_TRUE(changedCells(base, base, kSixteenthCells).empty());
    auto moved = base;
    moved[0].startBeat += 0.25;
    EXPECT_EQ(changedCells(base, moved, kSixteenthCells).size(), 2u) << "the cell it left and the cell it entered";
}

TEST(DrumIdeasRandomizeTest, KeepKickAndSnareKeepsThemExactlyAndRandomizesTheRest) {
    const auto base = starter(Style::Rock, fourBars());
    std::vector<synth::MidiNote> expected;
    for (const auto& n : base)
        if (isKick(n.pitch) || isSnare(n.pitch))
            expected.push_back(n);
    for (int seed = 1; seed <= 20; ++seed) {
        const auto out = randomize(base, fourBars(), 0.6, true, seed).notes;
        std::vector<synth::MidiNote> keptOnes;
        for (const auto& n : out)
            if (isKick(n.pitch) || isSnare(n.pitch))
                keptOnes.push_back(n);
        ASSERT_EQ(keptOnes.size(), expected.size()) << "seed " << seed << " adds no kick or snare";
        for (size_t i = 0; i < expected.size(); ++i) {
            EXPECT_EQ(keptOnes[i].startBeat, expected[i].startBeat);
            EXPECT_EQ(keptOnes[i].pitch, expected[i].pitch);
            EXPECT_EQ(keptOnes[i].velocity, expected[i].velocity);
        }
    }
    const auto a = randomize(base, fourBars(), 0.6, true, 1).notes;
    const auto b = randomize(base, fourBars(), 0.6, true, 2).notes;
    EXPECT_NE(a.size() == b.size() && std::equal(a.begin(), a.end(), b.begin(),
                                                 [](const auto& x, const auto& y) {
                                                     return x.startBeat == y.startBeat && x.pitch == y.pitch;
                                                 }),
              true)
        << "the other drums change with the seed";
}

TEST(DrumIdeasRandomizeTest, WithoutKeepItBuildsAKickAndSnareToo) {
    const auto out = randomize({}, fourBars(), 0.5, false, 5).notes;
    EXPECT_TRUE(hasNote(out, 0.0, 36));
    EXPECT_TRUE(std::any_of(out.begin(), out.end(), [](const auto& n) { return isSnare(n.pitch); }));
}

TEST(DrumIdeasRandomizeTest, DensityScalesHowManyHits) {
    size_t sparse = 0, busy = 0;
    for (int seed = 1; seed <= 20; ++seed) {
        sparse += randomize({}, fourBars(), 0.05, false, seed).notes.size();
        busy += randomize({}, fourBars(), 0.95, false, seed).notes.size();
        EXPECT_LT(randomize({}, fourBars(), 0.05, false, seed).notes.size(),
                  randomize({}, fourBars(), 0.95, false, seed).notes.size())
            << "seed " << seed;
    }
    EXPECT_GT(busy, sparse * 2);
    EXPECT_GT(sparse, 0u);
}

TEST(DrumIdeasRandomizeTest, IsDeterministicForASeed) {
    const auto a = randomize({}, fourBars(), 0.5, false, 11);
    const auto b = randomize({}, fourBars(), 0.5, false, 11);
    EXPECT_EQ(a.notes.size(), b.notes.size());
    EXPECT_EQ(a.changed, b.changed);
}

//==============================================================================
// Fills

namespace {

struct Hit {
    double start;
    int pitch;
    int velocity;
    int repeat;
    bool operator==(const Hit& o) const {
        return std::abs(start - o.start) < 1.0e-9 && pitch == o.pitch && velocity == o.velocity && repeat == o.repeat;
    }
};

std::vector<Hit> hitsOf(const std::vector<synth::MidiNote>& notes, int pitch = -1) {
    std::vector<Hit> out;
    for (const auto& n : notes)
        if (pitch < 0 || n.pitch == pitch)
            out.push_back({n.startBeat, n.pitch, n.velocity, n.repeat});
    return out;
}

synth::MidiNote noteAt(double start, int pitch, int velocity = 100) {
    synth::MidiNote n;
    n.startBeat = start;
    n.lengthBeats = 0.25;
    n.pitch = pitch;
    n.velocity = velocity;
    return n;
}

Grid bars(int count) { return {4.0 * count, 4.0, 0.25}; }

} // namespace

TEST(DrumFillTest, ASnareRollInAOneBarClipIsFourRisingSixteenthsOnTheLastBeatWithRepeatOnTheLastTwo) {
    const auto result = addFill({}, bars(1), Fill::SnareRoll, false);
    EXPECT_EQ(hitsOf(result),
              (std::vector<Hit>{{3.0, 38, 60, 1}, {3.25, 38, 80, 1}, {3.5, 38, 100, 2}, {3.75, 38, 120, 2}}));
    for (const auto& n : result)
        EXPECT_DOUBLE_EQ(n.lengthBeats, 0.25);
}

TEST(DrumFillTest, ATomFillInAOneBarClipIsEightSixteenthsDownTheTomsOnTheLastTwoBeats) {
    const auto result = addFill({}, bars(1), Fill::TomFill, false);
    EXPECT_EQ(hitsOf(result), (std::vector<Hit>{{2.0, 50, 100, 1},
                                                {2.25, 50, 100, 1},
                                                {2.5, 48, 100, 1},
                                                {2.75, 48, 100, 1},
                                                {3.0, 47, 100, 1},
                                                {3.25, 47, 100, 1},
                                                {3.5, 45, 100, 1},
                                                {3.75, 45, 100, 1}}));
}

TEST(DrumFillTest, TheFillReplacesEverythingInItsSpanExceptKicksAndLeavesTheRest) {
    const std::vector<synth::MidiNote> before{noteAt(2.5, 38),  noteAt(3.0, 42), noteAt(3.0, 36), noteAt(3.5, 35),
                                              noteAt(3.75, 46), noteAt(0.0, 36), noteAt(2.0, 42)};
    const auto roll = addFill(before, bars(1), Fill::SnareRoll, false);
    EXPECT_EQ(hitsOf(roll, 42), (std::vector<Hit>{{2.0, 42, 100, 1}}))
        << "the hat in the last beat goes, the one before stays";
    EXPECT_EQ(hitsOf(roll, 46).size(), 0u);
    EXPECT_EQ(hitsOf(roll, 36), (std::vector<Hit>{{0.0, 36, 100, 1}, {3.0, 36, 100, 1}}));
    EXPECT_EQ(hitsOf(roll, 35), (std::vector<Hit>{{3.5, 35, 100, 1}})) << "kicks 35 and 36 both stay";
    EXPECT_EQ(hitsOf(roll, 38).size(), 5u) << "the snare before the span stays, plus four roll hits";
    EXPECT_TRUE(hitsOf(roll, 38).front() == (Hit{2.5, 38, 100, 1}));

    const auto fill = addFill(before, bars(1), Fill::TomFill, false);
    EXPECT_EQ(hitsOf(fill, 38).size(), 0u) << "the two beat span takes the snare at 2.5 too";
    EXPECT_EQ(hitsOf(fill, 42), (std::vector<Hit>{}));
    EXPECT_EQ(hitsOf(fill, 36).size(), 2u);
}

TEST(DrumFillTest, WithoutEveryFourthBarOnlyTheLastBarGetsAFillWhateverTheClipLength) {
    for (const int count : {1, 2, 4, 8}) {
        const auto result = addFill({}, bars(count), Fill::SnareRoll, false);
        const auto hits = hitsOf(result);
        ASSERT_EQ(hits.size(), 4u) << count;
        EXPECT_DOUBLE_EQ(hits.front().start, 4.0 * count - 1.0) << count;
    }
}

TEST(DrumFillTest, EveryFourthBarFillsBarsFourEightAndSoOnAndTheLastBarOfAShortClip) {
    EXPECT_EQ(fillBars(bars(1), true), (std::vector<int>{0}));
    EXPECT_EQ(fillBars(bars(3), true), (std::vector<int>{2})) << "under 4 bars: the last bar";
    EXPECT_EQ(fillBars(bars(4), true), (std::vector<int>{3})) << "at 4 bars the toggle changes nothing";
    EXPECT_EQ(fillBars(bars(6), true), (std::vector<int>{3}));
    EXPECT_EQ(fillBars(bars(8), true), (std::vector<int>{3, 7}));
    EXPECT_EQ(fillBars(bars(12), true), (std::vector<int>{3, 7, 11}));
    EXPECT_EQ(fillBars(bars(8), false), (std::vector<int>{7}));

    EXPECT_EQ(hitsOf(addFill({}, bars(4), Fill::SnareRoll, true)),
              hitsOf(addFill({}, bars(4), Fill::SnareRoll, false)));
    const auto eight = hitsOf(addFill({}, bars(8), Fill::SnareRoll, true));
    ASSERT_EQ(eight.size(), 8u);
    EXPECT_DOUBLE_EQ(eight.front().start, 15.0);
    EXPECT_DOUBLE_EQ(eight[4].start, 31.0);
    const auto tom = hitsOf(addFill({}, bars(8), Fill::TomFill, true));
    ASSERT_EQ(tom.size(), 16u);
    EXPECT_DOUBLE_EQ(tom.front().start, 14.0);
    EXPECT_DOUBLE_EQ(tom[8].start, 30.0);
}

TEST(DrumFillTest, AFillIsDeterministicAndRepeatingItChangesNothing) {
    const std::vector<synth::MidiNote> before{noteAt(0.0, 36), noteAt(3.5, 42), noteAt(5.0, 38)};
    const auto once = addFill(before, bars(2), Fill::TomFill, false);
    EXPECT_EQ(hitsOf(once), hitsOf(addFill(before, bars(2), Fill::TomFill, false)));
    EXPECT_EQ(hitsOf(addFill(once, bars(2), Fill::TomFill, false)), hitsOf(once)) << "the same span replaces itself";
    EXPECT_EQ(hitsOf(once, 42).size(), 1u) << "the hat at 3.5 is before the last bar's span";
}

TEST(DrumFillTest, ABarCutShortByTheClipEndKeepsOnlyTheHitsInsideTheClip) {
    const auto none = addFill({}, {5.0, 4.0, 0.25}, Fill::SnareRoll, false);
    EXPECT_TRUE(none.empty()) << "the last bar's final beat starts at 7, past the 5 beat clip";
    EXPECT_TRUE(addFill({}, {6.0, 4.0, 0.25}, Fill::TomFill, false).empty()) << "and its last two beats start at 6";
    const auto cut = addFill({}, {7.5, 4.0, 0.25}, Fill::SnareRoll, false);
    EXPECT_EQ(hitsOf(cut), (std::vector<Hit>{{7.0, 38, 60, 1}, {7.25, 38, 80, 1}})) << "hits from 7.5 on are dropped";
}

TEST(DrumFillTest, TheNamesAreSentenceCase) {
    EXPECT_EQ(fillName(Fill::SnareRoll), "Snare roll");
    EXPECT_EQ(fillName(Fill::TomFill), "Tom fill");
}

//==============================================================================
// Leaning toward a style

namespace {

size_t sharedWithStarter(const std::vector<synth::MidiNote>& notes, Style style, const Grid& grid) {
    const auto target = starter(style, grid);
    size_t count = 0;
    for (const auto& n : notes)
        count += (size_t)hasNote(target, n.startBeat, n.pitch);
    return count;
}

} // namespace

// Regression test for FRO1560: takes ignored the lit genre.
TEST(DrumIdeasVaryTest, WithoutAStyleTheResultIsByteIdenticalToBefore) {
    const auto base = starter(Style::Rock, fourBars());
    for (int seed = 1; seed <= 10; ++seed) {
        const auto plain = vary(base, fourBars(), 0.5, seed);
        const auto none = vary(base, fourBars(), 0.5, seed, std::nullopt);
        ASSERT_EQ(plain.notes.size(), none.notes.size());
        for (size_t i = 0; i < plain.notes.size(); ++i) {
            EXPECT_EQ(plain.notes[i].pitch, none.notes[i].pitch);
            EXPECT_EQ(plain.notes[i].startBeat, none.notes[i].startBeat);
            EXPECT_EQ(plain.notes[i].velocity, none.notes[i].velocity);
        }
        EXPECT_EQ(plain.changed, none.changed);
    }
}

TEST(DrumIdeasVaryTest, AStyleLeansTheTakeTowardItsStarterAndIsDeterministicPerSeed) {
    const auto base = starter(Style::Rock, fourBars());
    size_t plain = 0, leaning = 0;
    for (int seed = 1; seed <= 20; ++seed) {
        plain += sharedWithStarter(vary(base, fourBars(), 0.5, seed).notes, Style::Funk, fourBars());
        const auto a = vary(base, fourBars(), 0.5, seed, Style::Funk);
        const auto b = vary(base, fourBars(), 0.5, seed, Style::Funk);
        ASSERT_EQ(a.notes.size(), b.notes.size());
        for (size_t i = 0; i < a.notes.size(); ++i)
            EXPECT_TRUE(a.notes[i].pitch == b.notes[i].pitch && a.notes[i].startBeat == b.notes[i].startBeat);
        leaning += sharedWithStarter(a.notes, Style::Funk, fourBars());
    }
    EXPECT_GT(leaning, plain + 40) << "leaning " << leaning << " plain " << plain;
}

TEST(DrumIdeasVaryTest, LeaningKeepsProtectedHitsAndChangedCellsStayCorrect) {
    const auto base = starter(Style::Rock, fourBars());
    for (int seed = 1; seed <= 20; ++seed) {
        const auto result = vary(base, fourBars(), 0.5, seed, Style::HipHop);
        for (int bar = 0; bar < 4; ++bar) {
            EXPECT_TRUE(hasNote(result.notes, bar * 4.0, 36)) << "the first-beat kick stays";
            EXPECT_TRUE(hasNote(result.notes, bar * 4.0 + 1.0, 38)) << "the backbeat stays";
            EXPECT_TRUE(hasNote(result.notes, bar * 4.0 + 3.0, 38)) << "the backbeat stays";
        }
        EXPECT_EQ(result.changed, changedCells(base, result.notes, kSixteenthCells));
    }
}

TEST(DrumIdeasVaryTest, OnlyHitsOnTheClipsOwnStepGridAreAdded) {
    const Grid coarse{16.0, 4.0, 0.5}; // eighth-note steps: a style's sixteenth hits are off its grid
    const auto base = starter(Style::Rock, coarse);
    for (int seed = 1; seed <= 20; ++seed)
        for (const auto& n : vary(base, coarse, 1.0, seed, Style::Funk).notes) {
            const double steps = n.startBeat / 0.5;
            if (!hasNote(base, n.startBeat, n.pitch)) // a hit the take gained
                EXPECT_NEAR(steps, std::round(steps), 1.0e-6) << "pitch " << n.pitch << " at " << n.startBeat;
        }
}

// A one-bar clip with no style gives the take it gave before the changes were scaled by the clip's length.
TEST(DrumIdeasVaryTest, AOneBarClipKeepsItsTakePerSeed) {
    const Grid oneBar{4.0, 4.0, 0.25};
    const auto base = starter(Style::Rock, oneBar);
    // Amounts 0, 0.4 and 1, each with seeds 1 to 3.
    const juce::int64 expected[] = {3824516007324355798LL,  -5369196530222188163LL, -2387564366580579652LL,
                                    3328084639800176589LL,  85822062140127161LL,    1737510207079078192LL,
                                    -4111145797749361377LL, -7214971635681647045LL, -7416247040669929627LL};
    size_t at = 0;
    for (const double amount : {0.0, 0.4, 1.0})
        for (int seed = 1; seed <= 3; ++seed) {
            juce::String all;
            for (const auto& n : vary(base, oneBar, amount, seed).notes)
                all << n.pitch << ':' << juce::roundToInt(n.startBeat * 1000.0) << ':' << n.velocity << ';';
            EXPECT_EQ(all.hashCode64(), expected[at++]) << amount << " seed " << seed;
        }
}
