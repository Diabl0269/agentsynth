// Tests for Transport/PunchRoll.h: what playing from a beat records of the punch range, over the loop and under a tempo
// change.

#include "Transport/PunchRoll.h"
#include "Transport/TempoMap.h"
#include <gtest/gtest.h>

using synth::PunchLoop;
using synth::punchRollFrom;
using synth::secondsToPunchEntry;

namespace {
const PunchLoop kNoLoop{};
} // namespace

TEST(PunchRoll, FromBeforeTheRangeTheWholeRangeIsAhead) {
    const auto roll = punchRollFrom(1.0, kNoLoop, 4.0, 8.0, true);
    ASSERT_TRUE(roll);
    EXPECT_DOUBLE_EQ(roll->entryBeat, 4.0);
    EXPECT_DOUBLE_EQ(roll->outBeat, 8.0);
    EXPECT_FALSE(roll->afterWrap);
}

TEST(PunchRoll, FromInsideTheRangeTheTakeBeginsAtThePlayhead) {
    const auto roll = punchRollFrom(5.5, kNoLoop, 4.0, 8.0, true);
    ASSERT_TRUE(roll);
    EXPECT_DOUBLE_EQ(roll->entryBeat, 5.5);
    EXPECT_DOUBLE_EQ(roll->outBeat, 8.0);
    EXPECT_FALSE(punchRollFrom(5.5, kNoLoop, 4.0, 8.0, false)) << "not pressed there, and nothing brings it round";
}

TEST(PunchRoll, FromPastTheRangeOnlyALoopBringsItRound) {
    EXPECT_FALSE(punchRollFrom(8.0, kNoLoop, 4.0, 8.0, true));
    const auto roll = punchRollFrom(9.0, {true, 2.0, 12.0}, 4.0, 8.0, true);
    ASSERT_TRUE(roll);
    EXPECT_TRUE(roll->afterWrap);
    EXPECT_DOUBLE_EQ(roll->entryBeat, 4.0);
    EXPECT_FALSE(punchRollFrom(13.0, {true, 2.0, 12.0}, 4.0, 8.0, true)) << "started past the loop it never folds";
}

TEST(PunchRoll, ALoopThatMissesTheRangeNeverRecords) {
    EXPECT_FALSE(punchRollFrom(1.0, {true, 0.0, 4.0}, 4.0, 8.0, true)) << "the loop folds back before In";
    EXPECT_FALSE(punchRollFrom(9.0, {true, 8.5, 12.0}, 4.0, 8.0, true)) << "the loop begins after Out";
}

TEST(PunchRoll, TheLoopCutsTheRangeAtItsEdges) {
    const auto cutEnd = punchRollFrom(1.0, {true, 0.0, 6.0}, 4.0, 8.0, true);
    ASSERT_TRUE(cutEnd);
    EXPECT_DOUBLE_EQ(cutEnd->outBeat, 6.0);
    const auto cutStart = punchRollFrom(9.0, {true, 5.0, 12.0}, 4.0, 8.0, true);
    ASSERT_TRUE(cutStart);
    EXPECT_DOUBLE_EQ(cutStart->entryBeat, 5.0);
}

TEST(PunchRoll, AnEmptyRangeIsNoRoll) { EXPECT_FALSE(punchRollFrom(0.0, kNoLoop, 4.0, 4.0, true)); }

TEST(PunchRoll, SecondsToTheEntryFollowTheTempoAndTheWrap) {
    synth::TempoChangeList changes;
    changes.items[0].bar = 1; // beat 4 on
    changes.items[0].bpm = 60.0;
    changes.count = 1;
    const synth::TempoMapData map(120.0, 4, 4, changes);
    const auto ahead = punchRollFrom(2.0, kNoLoop, 6.0, 8.0, true);
    ASSERT_TRUE(ahead);
    EXPECT_NEAR(secondsToPunchEntry(*ahead, 2.0, kNoLoop, map), 1.0 + 2.0, 1.0e-9);
    const PunchLoop loop{true, 2.0, 10.0};
    const auto round = punchRollFrom(9.0, loop, 3.0, 5.0, true);
    ASSERT_TRUE(round);
    EXPECT_NEAR(secondsToPunchEntry(*round, 9.0, loop, map), 1.0 + 0.5, 1.0e-9);
}
