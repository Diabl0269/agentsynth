// The numbers beside the drum Ideas sliders, the clip-length scaling of a take and the rule that keeps or clears the
// takes. Plain functions and one plain class: no window.
#include "UI/DrumMachine/DrumIdeas.h"
#include "UI/DrumMachine/DrumIdeasCounts.h"
#include "UI/DrumMachine/DrumIdeasState.h"
#include <gtest/gtest.h>
#include <iostream>

using namespace synth::ui::drumideas;

namespace {

const synth::DrumCellGrid kSixteenthCells(4.0, 0.25);

Grid barsOf(int bars, double step = 0.25) { return {bars * 4.0, 4.0, step}; }

bool has(const std::vector<synth::MidiNote>& notes, const synth::MidiNote& hit) {
    for (const auto& n : notes)
        if (n.pitch == hit.pitch && std::abs(n.startBeat - hit.startBeat) < 1.0e-6)
            return true;
    return false;
}

double meanChanged(const std::vector<synth::MidiNote>& base, const Grid& grid, double amount) {
    double total = 0.0;
    for (int seed = 1; seed <= 20; ++seed) {
        const auto diff = diffHits(base, vary(base, grid, amount, seed).notes, grid.cellGrid());
        total += diff.added + diff.gone;
    }
    return total / 20.0;
}

DrumIdeasState makeState() {
    return DrumIdeasState([seed = 100]() mutable { return seed++; });
}

} // namespace

TEST(DrumIdeasCountsTest, ALeaningTakeNeverPutsBackAHitItsSourceHad) {
    const auto grid = barsOf(2);
    const auto source = starter(Style::Funk, grid);
    for (int seed = 1; seed <= 30; ++seed) {
        const auto plain = vary(source, grid, 1.0, seed).notes;
        const auto leaning = vary(source, grid, 1.0, seed, Style::Funk).notes;
        for (const auto& hit : source)
            EXPECT_EQ(has(leaning, hit), has(plain, hit))
                << "seed " << seed << ", pitch " << hit.pitch << " at " << hit.startBeat;
    }
}

TEST(DrumIdeasCountsTest, ALongerClipChangesMoreHits) {
    const double one = meanChanged(starter(Style::Rock, barsOf(1)), barsOf(1), 0.4);
    const double four = meanChanged(starter(Style::Rock, barsOf(4)), barsOf(4), 0.4);
    EXPECT_GT(four, one * 2.5) << "one bar " << one << ", four bars " << four;
}

TEST(DrumIdeasCountsTest, HitsThatChangeStartAtOneAndNeverGoDownAsTheSliderRises) {
    const auto grid = barsOf(4);
    ChangeCounter counter;
    counter.reset(starter(Style::Rock, grid), grid, Style::Funk);
    EXPECT_FALSE(counter.ready(0.0));
    while (!counter.ready(1.0))
        counter.advance();
    int last = 1;
    for (int percent = 0; percent <= 100; ++percent) {
        const int count = counter.at(percent / 100.0);
        EXPECT_GE(count, last) << percent;
        last = count;
    }
    EXPECT_GT(counter.at(1.0), counter.at(0.0));
}

TEST(DrumIdeasCountsTest, TheCountIsAboutWhatTheTakesDo) {
    const auto grid = barsOf(2);
    const auto base = starter(Style::Rock, grid);
    ChangeCounter counter;
    counter.reset(base, grid, std::nullopt);
    while (!counter.ready(0.4))
        counter.advance();
    EXPECT_NEAR(counter.at(0.4), meanChanged(base, grid, 0.4), 3.0);
}

TEST(DrumIdeasCountsTest, HitsThatPlayAreWhatANewPatternGivesOnAverage) {
    const auto grid = barsOf(2);
    const auto base = starter(Style::Rock, grid);
    for (const bool keep : {false, true})
        for (const double density : {0.1, 0.5, 0.9}) {
            double total = 0.0;
            for (int seed = 1; seed <= 200; ++seed)
                total += static_cast<double>(randomize(base, grid, density, keep, seed).notes.size());
            EXPECT_NEAR(expectedHits(base, grid, density, keep), total / 200.0, 1.5) << density << " " << keep;
        }
}

TEST(DrumIdeasCountsTest, DiffHitsCountsCellsGainedAndLostAndIgnoresLoudness) {
    const auto base = starter(Style::Rock, barsOf(1));
    auto after = base;
    for (auto& note : after)
        note.velocity = 30;
    EXPECT_EQ(diffHits(base, after, kSixteenthCells).added + diffHits(base, after, kSixteenthCells).gone, 0);
    after.front().startBeat += 0.25;
    EXPECT_EQ(diffHits(base, after, kSixteenthCells).added, 1);
    EXPECT_EQ(diffHits(base, after, kSixteenthCells).gone, 1);
}

// Prints what a full count of a long busy clip costs; the panel takes it in 4 ms slices.
TEST(DrumIdeasCountsTest, ALongBusyClipIsCountedOneTakeAtATime) {
    const auto grid = barsOf(32);
    const auto base = randomize({}, grid, 1.0, false, 1).notes;
    ChangeCounter counter;
    counter.reset(base, grid, Style::Funk);
    double worst = 0.0, total = 0.0;
    int takes = 0;
    while (!counter.ready(1.0)) {
        const double before = juce::Time::getMillisecondCounterHiRes();
        counter.advance();
        const double took = juce::Time::getMillisecondCounterHiRes() - before;
        worst = std::max(worst, took);
        total += took;
        ++takes;
    }
    std::cout << "[ count ] " << base.size() << " hits: " << takes << " takes, " << total << " ms in all, worst take "
              << worst << " ms" << std::endl;
    EXPECT_EQ(takes, ChangeCounter::kLevels * ChangeCounter::kSeeds);
}

//==============================================================================
TEST(DrumIdeasStateTest, TakesSurviveUsingOneAndComingBack) {
    const auto grid = barsOf(1);
    const auto base = starter(Style::Rock, grid);
    auto state = makeState();
    state.sync(base, grid);
    state.make(Side::Change);
    ASSERT_EQ(state.takes(Side::Change).size(), 3u);
    const auto second = state.takes(Side::Change)[1];
    state.sync(second, grid);
    EXPECT_EQ(state.used(Side::Change), 1);
    state.sync(base, grid);
    EXPECT_EQ(state.used(Side::Change), -1);
    EXPECT_EQ(state.takes(Side::Change).size(), 3u);
}

TEST(DrumIdeasStateTest, AnyOtherChangeOfTheClipGridOrLengthClearsTheTakes) {
    const auto grid = barsOf(1);
    const auto base = starter(Style::Rock, grid);
    const auto cleared = [&](std::vector<synth::MidiNote> notes, const Grid& now) {
        auto state = makeState();
        state.sync(base, grid);
        state.make(Side::Change);
        state.sync(notes, now);
        return state.takes(Side::Change).empty();
    };
    auto louder = base;
    louder.front().velocity -= 1;
    auto rolled = base;
    rolled.front().repeat = 2;
    EXPECT_TRUE(cleared(louder, grid)) << "loudness is part of the pattern";
    EXPECT_TRUE(cleared(rolled, grid));
    EXPECT_TRUE(cleared(base, barsOf(2))) << "length";
    EXPECT_TRUE(cleared(base, barsOf(1, 0.5))) << "grid";
    EXPECT_FALSE(cleared(base, grid));
}

TEST(DrumIdeasStateTest, MoreTakesAfterUsingOneStartFromTheClipAsItIsNow) {
    const auto grid = barsOf(1);
    const auto base = starter(Style::Rock, grid);
    auto state = makeState();
    state.sync(base, grid);
    state.make(Side::Change);
    const auto first = state.takes(Side::Change)[0];
    state.sync(first, grid);
    state.make(Side::Change);
    EXPECT_TRUE(samePattern(state.base(Side::Change), first));
    EXPECT_EQ(state.used(Side::Change), -1);
}

TEST(DrumIdeasStateTest, RemakingKeepsTheSeedsAndMakingAgainDoesNot) {
    const auto grid = barsOf(1);
    auto state = makeState();
    state.sync(starter(Style::Rock, grid), grid);
    EXPECT_FALSE(state.remake(Side::Change)) << "nothing to remake yet";
    state.make(Side::Change);
    const auto takes = state.takes(Side::Change);
    ASSERT_TRUE(state.remake(Side::Change));
    for (int i = 0; i < 3; ++i)
        EXPECT_TRUE(samePattern(state.takes(Side::Change)[(size_t)i], takes[(size_t)i]));
    state.make(Side::Change);
    EXPECT_FALSE(samePattern(state.takes(Side::Change)[0], takes[0]));
}

TEST(DrumIdeasStateTest, AnEmptyClipHasNoKickAndSnareToKeep) {
    const auto grid = barsOf(1);
    auto state = makeState();
    state.setKeep(true);
    state.sync({}, grid);
    EXPECT_FALSE(state.keepsKickAndSnare());
    state.make(Side::Randomize);
    bool anyKick = false;
    for (const auto& take : state.takes(Side::Randomize))
        for (const auto& note : take)
            anyKick = anyKick || isKick(note.pitch);
    EXPECT_TRUE(anyKick) << "a new pattern on an empty clip still has a kick";
}

// The count beside "Hits that play" and the takes read one keep rule, also once the clip has been emptied.
TEST(DrumIdeasStateTest, TheCountMatchesTheTakesWithKeepOnAnEmptiedClip) {
    const auto grid = barsOf(1);
    auto state = makeState();
    state.setKeep(true);
    state.sync(starter(Style::House, grid), grid);
    EXPECT_TRUE(state.keepsKickAndSnare());
    state.sync({}, grid);
    const double density = state.amount(Side::Randomize) / 100.0;
    const int counted = expectedHits(state.base(Side::Randomize), grid, density, state.keepsKickAndSnare());
    double made = 0.0;
    for (int round = 0; round < 40; ++round) {
        state.make(Side::Randomize);
        for (const auto& take : state.takes(Side::Randomize))
            made += static_cast<double>(take.size());
    }
    EXPECT_NEAR(counted, made / 120.0, 2.0);
}
