// SectionDropPlanTests.cpp -- sectionstrip::planSectionDrop, the one function the Sections strip's drop line, its
// neighbours' make-room glide and the drop's commit all read: where a dragged block lands and where the rest end up.
#include "UI/Timeline/TimelineSectionStrip/SectionDropPlan.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

using namespace synth::ui::sectionstrip;

namespace {
// A over 0..8, B over 8..12, C over 12..20, at 40 px per beat and four beats a bar.
const std::vector<PlacedSpan> kSong{{1, 0.0, 8.0}, {2, 8.0, 4.0}, {3, 12.0, 8.0}};
DropPlan plan(std::int64_t id, double rawStart, bool copy, bool makeRoom) {
    return planSectionDrop(kSong, id, rawStart, copy, makeRoom, 4.0, 40.0);
}
} // namespace

TEST(SectionDropPlanTest, AMakeRoomMoveLandsInTheLayoutWithItsOwnGapClosed) {
    // B and C close up to 0..4 and 4..12 once A leaves; nearer B's start than its end: before B.
    auto p = plan(1, 1.0, false, true);
    EXPECT_DOUBLE_EQ(p.landing, 0.0);
    EXPECT_DOUBLE_EQ(*p.startOf(2), 8.0);
    EXPECT_DOUBLE_EQ(*p.startOf(3), 12.0);
    // Over C, nearer its start: between B and C.
    p = plan(1, 7.0, false, true);
    EXPECT_DOUBLE_EQ(p.landing, 4.0);
    EXPECT_DOUBLE_EQ(*p.startOf(2), 0.0);
    EXPECT_DOUBLE_EQ(*p.startOf(3), 12.0);
    // Past C's end: after C, at the nearest bar.
    p = plan(1, 13.0, false, true);
    EXPECT_DOUBLE_EQ(p.landing, 12.0);
    EXPECT_DOUBLE_EQ(*p.startOf(3), 4.0);
    EXPECT_FALSE(p.startOf(1).has_value()) << "the moved block is not one of the others";
}

// Regression test for FRO2211: a dragged block landed one place short of where it was held, always back towards where
// it came from, because its centre was compared with neighbours drawn a block's length away from the landing's layout.
TEST(SectionDropPlanTest, ABlockPassesANeighbourWhenItsLeadingEdgePassesTheNeighboursMiddle) {
    // A (0..8) dragged right: its right edge passes B's middle (10) when its left edge passes 2.
    EXPECT_DOUBLE_EQ(plan(1, 1.75, false, true).landing, 0.0);
    EXPECT_DOUBLE_EQ(plan(1, 2.25, false, true).landing, 4.0);
    // and C's middle (16) when its left edge passes 8.
    EXPECT_DOUBLE_EQ(plan(1, 7.75, false, true).landing, 4.0);
    EXPECT_DOUBLE_EQ(plan(1, 8.25, false, true).landing, 12.0);
    // C (12..20) dragged left: its left edge passes B's middle (10), then A's (4).
    EXPECT_DOUBLE_EQ(plan(3, 10.25, false, true).landing, 12.0);
    EXPECT_DOUBLE_EQ(plan(3, 9.75, false, true).landing, 8.0);
    EXPECT_DOUBLE_EQ(plan(3, 4.25, false, true).landing, 8.0);
    EXPECT_DOUBLE_EQ(plan(3, 3.75, false, true).landing, 0.0);
}

TEST(SectionDropPlanTest, CoverLandsAgainstTheBlocksAsTheyAreAndMarksWhatItOverlaps) {
    const auto p = plan(1, 9.0, false, false);
    EXPECT_DOUBLE_EQ(p.landing, 8.0);
    EXPECT_TRUE(p.isCovered(2));
    EXPECT_TRUE(p.isCovered(3));
    EXPECT_FALSE(p.startOf(2).has_value()) << "a covered block has no start after the drop";
}

TEST(SectionDropPlanTest, ACopyKeepsTheOriginalAndPushesWhatIsAtTheLanding) {
    const auto p = plan(1, 8.0, true, true);
    EXPECT_DOUBLE_EQ(p.landing, 8.0);
    EXPECT_DOUBLE_EQ(*p.startOf(1), 0.0) << "the original stays";
    EXPECT_DOUBLE_EQ(*p.startOf(2), 16.0);
    EXPECT_DOUBLE_EQ(*p.startOf(3), 20.0);
}

TEST(SectionDropPlanTest, TheLandingIsNeverBeforeTheSongStartNorInsideABlock) {
    EXPECT_DOUBLE_EQ(plan(2, -5.0, false, true).landing, 0.0);
    for (double raw = -4.0; raw < 30.0; raw += 0.25)
        for (const bool copy : {false, true})
            for (const bool makeRoom : {false, true})
                for (std::int64_t id = 1; id <= 3; ++id) {
                    const auto p = plan(id, raw, copy, makeRoom);
                    EXPECT_GE(p.landing, 0.0);
                    if (!makeRoom)
                        continue;
                    for (const auto& other : p.others) {
                        double length = 0.0;
                        for (const auto& s : kSong)
                            if (s.id == other.id)
                                length = s.length;
                        EXPECT_FALSE(p.landing > other.start + 1e-6 && p.landing < other.start + length - 1e-6)
                            << "raw " << raw << " id " << id << " lands inside " << other.id;
                    }
                }
}

namespace {
// A over 16..24 with bars 1-4 (0..16) free before it, B over 32..36 with a free gap of 8 between them.
const std::vector<PlacedSpan> kGapSong{{1, 16.0, 8.0}, {2, 32.0, 4.0}};
} // namespace

TEST(SectionDropPlanTest, ACopyIntoAFreeGapMovesNothingOnEitherSide) {
    const auto left = planSectionDrop(kGapSong, 1, 4.0, true, true, 4.0, 40.0);
    EXPECT_DOUBLE_EQ(left.landing, 4.0);
    EXPECT_FALSE(left.opensRoom);
    EXPECT_DOUBLE_EQ(*left.startOf(1), 16.0) << "the original stays";
    EXPECT_DOUBLE_EQ(*left.startOf(2), 32.0);
    // After the original, in the 8-beat gap before B: an 8-beat copy fits exactly.
    const auto right = planSectionDrop(kGapSong, 1, 24.0, true, true, 4.0, 40.0);
    EXPECT_DOUBLE_EQ(right.landing, 24.0);
    EXPECT_FALSE(right.opensRoom);
    EXPECT_DOUBLE_EQ(*right.startOf(2), 32.0);
}

TEST(SectionDropPlanTest, ACopyThatDoesNotFitStillPushesAndAMoveStillRipples) {
    // Landing at 28 puts the copy over B (32..36)? 28..36 overlaps B, so B is pushed by the 8 beats.
    const auto push = planSectionDrop(kGapSong, 1, 28.0, true, true, 4.0, 40.0);
    EXPECT_TRUE(push.opensRoom);
    EXPECT_DOUBLE_EQ(*push.startOf(2), 40.0);
    // A move always opens its span again: B to bar 1 pushes A later by B's length.
    const auto move = planSectionDrop(kGapSong, 2, 0.0, false, true, 4.0, 40.0);
    EXPECT_TRUE(move.opensRoom);
    EXPECT_DOUBLE_EQ(*move.startOf(1), 20.0);
}

TEST(SectionDropPlanTest, ACopySnapsItsRightEdgeToTheOriginalsLeftEdge) {
    // The copy is 8 long: its right edge at A's start (16) means a start of 8. The pointer is 3 px (0.075 beat) away.
    const auto p = planSectionDrop(kGapSong, 1, 8.075, true, true, 0.0, 40.0);
    EXPECT_DOUBLE_EQ(p.landing, 8.0);
    EXPECT_FALSE(p.opensRoom);
    // A move does not get that candidate: it lands on the grid (here none) where the pointer is.
    const auto move = planSectionDrop(kGapSong, 2, 12.075, false, true, 0.0, 40.0);
    EXPECT_NEAR(move.landing, 12.075, 1e-9);
}

TEST(SectionDropPlanTest, MusicLooseInTheSpanCountsAsTakenSoTheDropStillMakesRoom) {
    // A clip loose at 4..8 (in no block): a copy landing over bars 1-2 (0..8) would stack on it, so room opens.
    const std::vector<Span> clips{{4.0, 8.0}, {16.0, 24.0}};
    const auto p = planSectionDrop(kGapSong, 1, 0.0, true, true, 4.0, 40.0, clips);
    EXPECT_TRUE(p.opensRoom);
    // Music inside the span but no clip anywhere else: a copy into the free bars 1-4 opens nothing.
    EXPECT_FALSE(planSectionDrop(kGapSong, 1, 0.0, true, true, 4.0, 40.0, {{16.0, 24.0}}).opensRoom);
}

namespace {
struct Song {
    const char* name;
    std::vector<PlacedSpan> blocks;
};
// Equal blocks back to back, unequal ones, ones with free bars between them, and one that starts and ends off the bar.
const std::vector<Song> kSweepSongs{
    {"equal", {{1, 0.0, 16.0}, {2, 16.0, 16.0}, {3, 32.0, 16.0}, {4, 48.0, 16.0}}},
    {"unequal", {{1, 0.0, 4.0}, {2, 4.0, 32.0}, {3, 36.0, 8.0}, {4, 44.0, 12.0}}},
    {"gaps", {{1, 8.0, 8.0}, {2, 20.0, 4.0}, {3, 40.0, 16.0}}},
    {"off the bar", {{1, 0.0, 10.0}, {2, 13.0, 8.0}, {3, 32.0, 4.0}}},
};

// Every place a drop may land, worked out apart from the planner: each grid line and block edge that is not inside a
// block, in the layout the drop leaves (a make-room move closes the group's own span up first).
std::vector<double> spotsFor(const std::vector<PlacedSpan>& song, const std::vector<std::int64_t>& ids, bool copy,
                             bool makeRoom, double grid) {
    const auto isMember = [&](std::int64_t id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
    double first = 1.0e9, end = 0.0;
    for (const auto& block : song)
        if (isMember(block.id)) {
            first = std::min(first, block.start);
            end = std::max(end, block.start + block.length);
        }
    std::vector<Span> rest;
    for (const auto& block : song) {
        const bool inSpan = makeRoom && block.start >= first && block.start < end;
        if (!copy && (isMember(block.id) || inSpan))
            continue;
        const double shift = !copy && makeRoom && block.start >= end ? end - first : 0.0;
        rest.push_back({block.start - shift, block.start - shift + block.length});
    }
    std::vector<double> spots;
    if (!copy)
        spots.push_back(first);
    for (double line = 0.0; line <= 128.0; line += grid)
        spots.push_back(line);
    for (const auto& block : rest) {
        spots.push_back(block.start);
        spots.push_back(block.end);
    }
    spots.erase(std::remove_if(spots.begin(), spots.end(),
                               [&](double spot) {
                                   return std::any_of(rest.begin(), rest.end(), [spot](const Span& block) {
                                       return spot > block.start + 1e-6 && spot < block.end - 1e-6;
                                   });
                               }),
                spots.end());
    return spots;
}
} // namespace

// Guard for the land-off-aim kind: a pointer swept over the whole song in quarter-beat steps, for every block and a
// group, moved and copied, inserting and replacing, with Snap at a beat, a bar and four bars. The landing is never
// farther from the hold than the nearest place a drop may land.
TEST(SectionDropPlanTest, TheLandingIsTheNearestPlaceForEveryHoldBlockModeAndSnap) {
    for (const auto& song : kSweepSongs)
        for (const auto& ids : std::vector<std::vector<std::int64_t>>{{1}, {2}, {3}, {1, 2}, {1, 3}})
            for (const bool copy : {false, true})
                for (const bool makeRoom : {false, true})
                    for (const double grid : {1.0, 4.0, 16.0}) {
                        const auto spots = spotsFor(song.blocks, ids, copy, makeRoom, grid);
                        for (double raw = 0.1; raw <= 80.0; raw += 0.25) {
                            double nearest = 1.0e9;
                            for (const double spot : spots)
                                nearest = std::min(nearest, std::abs(spot - raw));
                            // 2000 px a beat, and never held on a whole beat: the 12 px pull of the block's far edge
                            // is out of the way.
                            const auto p = planGroupDrop(song.blocks, ids, raw, copy, makeRoom, grid, 2000.0);
                            ASSERT_NEAR(std::abs(p.landing - raw), nearest, 1e-6)
                                << song.name << " first id " << ids.front() << " of " << ids.size() << " raw " << raw
                                << " copy " << copy << " makeRoom " << makeRoom << " grid " << grid << " landed "
                                << p.landing;
                        }
                    }
}

// Guard for the drag-not-reversible kind: held where it started, a block stays there whatever Snap is, also a block
// that starts between two grid lines.
TEST(SectionDropPlanTest, ABlockHeldAtItsOwnStartStaysThereWhateverSnapIs) {
    for (const auto& song : kSweepSongs)
        for (const auto& block : song.blocks)
            for (const double grid : {0.0, 1.0, 4.0, 16.0})
                for (const bool makeRoom : {false, true}) {
                    const auto p = planSectionDrop(song.blocks, block.id, block.start, false, makeRoom, grid, 40.0);
                    EXPECT_DOUBLE_EQ(p.landing, block.start) << song.name << " " << block.id << " grid " << grid;
                    for (const auto& other : song.blocks)
                        if (other.id != block.id)
                            EXPECT_DOUBLE_EQ(p.startOf(other.id).value_or(-1.0), other.start) << song.name;
                }
}
