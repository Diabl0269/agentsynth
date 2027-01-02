// The tempo lane's points and the song's tempo made from each other: a ramp is a sloped segment, a jump a step, points
// stay where they are drawn, and a meter change is never lost when its tempo point goes.

#include "Transport/TempoMap.h"
#include "UI/Timeline/TempoLane/TempoLanePoints.h"
#include <gtest/gtest.h>

using synth::AutomationLane;
using synth::TempoChange;
using synth::TempoMapData;
using synth::TransportDoc;

namespace {
constexpr int kHold = static_cast<int>(synth::BreakpointCurve::Hold);
constexpr int kLinear = static_cast<int>(synth::BreakpointCurve::Linear);

TransportDoc songWith(std::initializer_list<TempoChange> changes) {
    TransportDoc doc;
    for (const auto& change : changes)
        doc.changes.put(change);
    return doc;
}

TempoChange rampTo(int bar, double bpm) {
    TempoChange change{bar, bpm, 0, 0};
    change.ramp = true;
    return change;
}

TempoMapData mapOf(const TransportDoc& doc) {
    return {doc.bpm, doc.timeSigNumerator, doc.timeSigDenominator, doc.changes};
}
} // namespace

TEST(TempoLanePointsTest, ARampIsASlopedSegmentAndAJumpAStep) {
    // 120 held to bar 3, ramp to 60 at bar 7, jump to 120 at bar 10 (the board's picture).
    const auto doc = songWith({{2, 120.0, 0, 0}, rampTo(6, 60.0), {9, 120.0, 0, 0}});
    const auto points = synth::ui::tempoLanePoints(doc, mapOf(doc));
    ASSERT_EQ(points.size(), 4u);
    EXPECT_DOUBLE_EQ(points[1].beat, 8.0);
    EXPECT_EQ(points[0].curve, kHold);
    EXPECT_EQ(points[1].curve, kLinear) << "the segment into the ramp's point slopes";
    EXPECT_EQ(points[2].curve, kHold) << "a jump holds, then steps at the next point";
    EXPECT_DOUBLE_EQ(points[3].beat, 36.0);

    const auto back = synth::ui::tempoFromLanePoints(points, doc, mapOf(doc));
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(*back, doc);
}

// Regression test for FRO3486: a point went to its nearest bar line.
TEST(TempoLanePointsTest, APointStaysAtItsBeatAndAFirstPointMovedInTimeIsStillBarOne) {
    const TransportDoc doc;
    const std::vector<AutomationLane::Breakpoint> points{{1.0, 100.0, 0.0f, kLinear}, {9.7, 70.0, 0.0f, kHold}};
    const auto back = synth::ui::tempoFromLanePoints(points, doc, mapOf(doc));
    ASSERT_TRUE(back.has_value());
    EXPECT_DOUBLE_EQ(back->bpm, 100.0);
    ASSERT_EQ(back->changes.count, 1);
    EXPECT_EQ(back->changes.items[0].position(), synth::TempoPosition(2, 1.7));
    EXPECT_TRUE(back->changes.items[0].ramp);
}

TEST(TempoLanePointsTest, AFirstPointMovedPastItsNeighbourGoesBackToTheStartAndADeletedOneHandsBarOneOver) {
    const auto doc = songWith({{1, 90.0, 0, 0}, {3, 70.0, 0, 0}});
    // Bar 1's 120 dragged past the 90 at beat 4 to beat 6.
    const auto moved = synth::ui::tempoFromLanePoints(
        {{4.0, 90.0, 0.0f, kHold}, {6.0, 120.0, 0.0f, kHold}, {12.0, 70.0, 0.0f, kHold}}, doc, mapOf(doc));
    ASSERT_TRUE(moved.has_value());
    EXPECT_EQ(*moved, doc);

    const auto deleted =
        synth::ui::tempoFromLanePoints({{4.0, 90.0, 0.0f, kHold}, {12.0, 70.0, 0.0f, kHold}}, doc, mapOf(doc));
    ASSERT_TRUE(deleted.has_value());
    EXPECT_DOUBLE_EQ(deleted->bpm, 90.0);
}

TEST(TempoLanePointsTest, EditingOnePointKeepsAnotherOnesPlacePastTheEndOfItsShortenedBar) {
    TempoChange late{2, 80.0, 0, 0};
    late.offset = 3.0; // bar 3 is 2/4: it plays just before bar 4
    TempoChange hidden{2, 85.0, 0, 0};
    hidden.offset = 2.5; // and this one never sounds
    const auto doc = songWith({{2, 0.0, 2, 4}, hidden, late, {6, 100.0, 0, 0}});
    auto points = synth::ui::tempoLanePoints(doc, mapOf(doc));
    ASSERT_EQ(points.size(), 3u) << "two changes on one place show the one that plays";
    EXPECT_DOUBLE_EQ(points[1].value, 80.0);
    points[2].value = 110.0;
    const auto back = synth::ui::tempoFromLanePoints(points, doc, mapOf(doc));
    ASSERT_TRUE(back.has_value());
    auto expected = doc;
    expected.changes.items[3].bpm = 110.0;
    EXPECT_EQ(*back, expected);
}

TEST(TempoLanePointsTest, DeletingATempoPointKeepsTheMeterChangeOnItsBar) {
    const auto doc = songWith({{4, 90.0, 3, 4}});
    const std::vector<AutomationLane::Breakpoint> onlyBarOne{{0.0, 120.0, 0.0f, kHold}};
    const auto back = synth::ui::tempoFromLanePoints(onlyBarOne, doc, mapOf(doc));
    ASSERT_TRUE(back.has_value());
    ASSERT_EQ(back->changes.count, 1);
    EXPECT_EQ(back->changes.items[0].bar, 4);
    EXPECT_EQ(back->changes.items[0].numerator, 3);
    EXPECT_DOUBLE_EQ(back->changes.items[0].bpm, 0.0);
}

TEST(TempoLanePointsTest, ABentOrJumpCurveIsReadAsTheTempoCanPlayIt) {
    const TransportDoc doc;
    const std::vector<AutomationLane::Breakpoint> bent{
        {0.0, 120.0, 0.4f, static_cast<int>(synth::BreakpointCurve::Bezier)},
        {16.0, 60.0, 0.0f, static_cast<int>(synth::BreakpointCurve::Jump)},
        {32.0, 90.0, 0.0f, kHold}};
    const auto back = synth::ui::tempoFromLanePoints(bent, doc, mapOf(doc));
    ASSERT_TRUE(back.has_value());
    ASSERT_EQ(back->changes.count, 2);
    EXPECT_TRUE(back->changes.items[0].ramp) << "a bend is a straight ramp";
    EXPECT_FALSE(back->changes.items[1].ramp) << "a Jump segment is a jump";
    const auto reloaded = synth::ui::tempoLanePoints(*back, mapOf(*back));
    EXPECT_EQ(reloaded[0].curve, kLinear);
    EXPECT_EQ(reloaded[0].tension, 0.0f);
    EXPECT_EQ(reloaded[1].curve, kHold);
}

TEST(TempoLanePointsTest, TheRangeStaysPutForUsualTemposAndWidensForOthers) {
    // Adding or undoing a ramp to 60 leaves the scale where it was, so the curve glides instead of rescaling.
    EXPECT_EQ(synth::ui::tempoLaneRange(songWith({})), std::make_pair(40.0, 200.0));
    EXPECT_EQ(synth::ui::tempoLaneRange(songWith({rampTo(4, 60.0), {8, 140.0, 0, 0}})), std::make_pair(40.0, 200.0));
    EXPECT_EQ(synth::ui::tempoLaneRange(songWith({{8, 250.0, 0, 0}, {12, 30.0, 0, 0}})), std::make_pair(5.0, 280.0));
}
