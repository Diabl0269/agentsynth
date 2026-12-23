// The Groove maths over every grid the piano roll can be on (the guard for bug kind "a musical edit reads a setting the
// dialog does not show": a quarter grid used to pile eighths onto each other, a 1/16 grid left a feel unchanged).
// Timeline/GrooveMath.h: a feel reads its own grid from the clip it is copied from; swing, drift and feel never merge
// two notes, never reorder them, and an amount of 0 moves nothing.

#include "Timeline/GrooveMath.h"
#include <gtest/gtest.h>
#include <set>

namespace {
using synth::Clip;
using synth::MidiNote;
namespace groove = synth::groove;

Clip clipWithStarts(double length, std::initializer_list<double> starts) {
    Clip clip;
    clip.lengthBeats = length;
    for (const double start : starts) {
        MidiNote note;
        note.startBeat = start;
        clip.notes.push_back(note);
    }
    return clip;
}

const std::vector<double> kStraightEighths{0.0, 0.5, 1.0, 1.5, 2.0, 2.5, 3.0, 3.5};
const std::vector<double> kStraightSixteenths{0.0, 0.25, 0.5, 0.75, 1.0, 1.25, 1.5, 1.75,
                                              2.0, 2.25, 2.5, 2.75, 3.0, 3.25, 3.5, 3.75};

std::size_t distinctCount(const std::vector<double>& values) {
    std::set<long long> keys;
    for (const double v : values)
        keys.insert(std::llround(v * 1.0e6));
    return keys.size();
}
} // namespace

TEST(GrooveFeelGridTest, AShuffledClipIsReadOnATripletGridAndAStraightOneOnItsOwn) {
    EXPECT_NEAR(groove::feelGridOf(clipWithStarts(4.0, {0.0, 0.67, 1.0, 1.67})), 1.0 / 3.0, 1e-9);
    EXPECT_NEAR(groove::feelGridOf(clipWithStarts(4.0, {0.0, 0.5, 1.0, 1.5})), 0.5, 1e-9);
    EXPECT_NEAR(groove::feelGridOf(clipWithStarts(4.0, {0.0, 0.25, 0.5, 0.75})), 0.25, 1e-9);
    EXPECT_NEAR(groove::feelGridOf(clipWithStarts(4.0, {0.0, 0.25})), 0.25, 1e-9)
        << "two sixteenths must not read as a triplet feel";
}

TEST(GrooveFeelGridTest, ALateBackbeatKeepsTheQuarterGridAndItsLateness) {
    const auto clip = clipWithStarts(4.0, {0.0, 1.1, 2.0, 3.1});
    EXPECT_NEAR(groove::feelGridOf(clip), 1.0, 1e-9);
    const auto feel = groove::feelOf(clip);
    EXPECT_NEAR(feel.offsets[1], 0.1, 1e-9);
    EXPECT_NEAR(feel.offsets[3], 0.1, 1e-9);
}

TEST(GrooveFeelGridTest, StraightTripletsAreReadOnTheTripletGrid) {
    EXPECT_NEAR(groove::feelGridOf(clipWithStarts(4.0, {0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0})), 1.0 / 3.0, 1e-9);
}

TEST(GrooveFeelGridTest, DivisionsAreNamedLikeTheGridMenu) {
    EXPECT_EQ(groove::divisionName(0.5), "1/8");
    EXPECT_EQ(groove::divisionName(1.0 / 3.0), "1/8T");
    EXPECT_EQ(groove::divisionName(0.123), "");
}

// The sweep: every roll grid x every source feel x every way of grooving. The result keeps every note, keeps the
// distinct starts distinct and in order, and an amount of 0 is the identity.
TEST(GrooveDivisionSweepTest, NoGridMergesNotesLosesThemOrReordersThem) {
    const std::vector<Clip> sources{
        clipWithStarts(4.0, {0.0, 0.67, 1.0, 1.67, 2.0, 2.67, 3.0, 3.67}), // shuffle
        clipWithStarts(4.0, {0.0, 1.0 / 3.0, 2.0 / 3.0, 1.0}),             // triplets
        clipWithStarts(4.0, {0.0, 1.1, 2.0, 3.1}),                         // late backbeat
    };
    const std::vector<std::vector<double>> targets{kStraightEighths, kStraightSixteenths};
    for (const double grid : {1.0, 0.5, 0.25, 0.125})
        for (const auto& target : targets)
            for (int mode = 0; mode < 2 + (int)sources.size(); ++mode) {
                groove::Feel feel;
                groove::Settings s;
                s.grid = grid;
                if (mode == 0)
                    s.swing = groove::percentToSwing(100.0);
                else if (mode == 1)
                    s.drift = 1.0;
                else {
                    feel = groove::feelOf(sources[(std::size_t)mode - 2]);
                    s.feel = &feel;
                }
                std::vector<double> units(target.size());
                for (std::size_t i = 0; i < units.size(); ++i)
                    units[i] = i % 2 == 0 ? 0.9 : -0.9;
                const auto out = groove::groovedStarts(target, 4.0, s, units);
                const auto label = "grid " + std::to_string(grid) + " mode " + std::to_string(mode);
                ASSERT_EQ(out.size(), target.size()) << label;
                EXPECT_EQ(distinctCount(out), distinctCount(target)) << label << ": no two notes may land together";
                for (std::size_t i = 1; i < out.size(); ++i)
                    EXPECT_LT(out[i - 1], out[i]) << label << ": notes keep their order";
                for (const double v : out) {
                    EXPECT_GE(v, 0.0) << label;
                    EXPECT_LT(v, 4.0) << label;
                }
                s.amount = 0.0;
                EXPECT_EQ(groove::groovedStarts(target, 4.0, s, units), target)
                    << label << ": amount 0 is the identity";
            }
}

TEST(GrooveDivisionSweepTest, TheShuffleFeelShufflesStraightEighthsWhateverTheRollsGrid) {
    const auto feel = groove::feelOf(clipWithStarts(4.0, {0.0, 0.67, 1.0, 1.67, 2.0, 2.67, 3.0, 3.67}));
    for (const double grid : {1.0, 0.5, 0.25, 0.125}) {
        groove::Settings s;
        s.grid = grid;
        s.feel = &feel;
        const auto out = groove::groovedStarts(kStraightEighths, 4.0, s, {});
        for (std::size_t i = 0; i < out.size(); ++i)
            EXPECT_NEAR(out[i], i % 2 == 0 ? 0.5 * (double)i : 0.5 * (double)i + 0.17, 0.005) << "grid " << grid;
    }
}

TEST(GrooveDivisionSweepTest, AnAmountScalesTheWholeMoveSoHalfLandsHalfwayToTheFeel) {
    const auto feel = groove::feelOf(clipWithStarts(4.0, {0.0, 0.67, 1.0, 1.67}));
    groove::Settings s;
    s.feel = &feel;
    s.amount = 0.5;
    const auto out = groove::groovedStarts({0.0, 0.5, 1.0, 1.5}, 4.0, s, {});
    EXPECT_NEAR(out[1], 0.5 + 0.5 * (0.67 - 0.5), 0.005);
    EXPECT_NEAR(out[0], 0.0, 1e-9);
}

TEST(GrooveDivisionSweepTest, EighthsOnAQuarterGridKeepTheirOffBeats) {
    groove::Settings s;
    s.grid = 1.0;
    s.swing = groove::percentToSwing(60.0);
    const auto out = groove::groovedStarts({0.0, 0.5, 1.0, 1.5}, 4.0, s, {});
    EXPECT_EQ(distinctCount(out), 4u);
    EXPECT_NEAR(out[1], 0.5, 1e-9) << "the off-beat stays: its quarter line belongs to the on-beat";
}

TEST(GrooveDivisionSweepTest, AChordSnapsAndMovesTogether) {
    groove::Settings s;
    s.grid = 0.5;
    s.swing = groove::percentToSwing(100.0);
    const auto out = groove::groovedStarts({0.0, 0.5, 0.5, 0.5}, 4.0, s, {0.0, 0.3, -0.3, 0.9});
    EXPECT_DOUBLE_EQ(out[1], out[2]);
    EXPECT_DOUBLE_EQ(out[2], out[3]);
}
