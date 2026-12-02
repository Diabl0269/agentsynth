// SegmentBendDragTests.cpp -- the pure maths of dragging the segment between two dots (SegmentBendDrag.h): which way a
// bend turns, the lane's half-way fraction and tension range (+-3), and the absolute drag: the curve passes under the
// pointer on every pixel, bends into the step with no wall, holds from the start row outward and jumps from the end
// row outward, every pixel moving the drawn line by no more than its share.
#include "DrawnLineMove.h"
#include "Timeline/AutomationKernel.h"
#include "UI/Layout/PointEditing/SegmentBendDrag.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <string>
#include <vector>

using namespace synth::ui;

namespace {
constexpr double kT = (double)synth::kMaxLaneTension;
constexpr double kBaseY = 500.0;
// The drawn width of the segment the older sweeps drag (a 4-beat segment at 40 px a beat).
constexpr double kWidthPx = 160.0;

double gammaOf(double t) { return std::exp2(2.0 * t); }

struct Seg {
    double startY;
    double endY;
    double span;
    double sign; // +1 when the end row is below the start row (a falling segment)
    double curveRow(double tension, double xp) const {
        return startY + (endY - startY) * std::pow(xp, gammaOf(tension));
    }
};

Seg makeSeg(bool rising, double span) {
    return rising ? Seg{kBaseY, kBaseY - span, span, -1.0} : Seg{kBaseY, kBaseY + span, span, 1.0};
}
} // namespace

TEST(SegmentBendDrag, UpwardSignFlipsForRisingAndFalling) {
    EXPECT_EQ(upwardBendSign(0.2, 0.8), -1.0f);
    EXPECT_EQ(upwardBendSign(0.8, 0.2), 1.0f);
}

TEST(SegmentBendDrag, MidFractionAndTensionRoundTripAcrossTheWholeRange) {
    EXPECT_NEAR(midFractionForTension(0.0f), 0.5, 1e-12);
    const double widest = std::exp2(2.0 * synth::kMaxLaneTension);
    EXPECT_EQ(minMidFraction(), std::pow(0.5, widest));
    EXPECT_NEAR(maxMidFraction(), std::pow(0.5, 1.0 / widest), 1e-12);
    for (float t = -2.5f; t <= 2.5f; t += 0.125f)
        EXPECT_NEAR(tensionForMidFraction(midFractionForTension(t)), t, 1e-4f) << t;
}

TEST(SegmentBendDrag, TensionForMidFractionClampsToTheLaneRange) {
    EXPECT_EQ(tensionForMidFraction(0.0), synth::kMaxLaneTension);
    EXPECT_EQ(tensionForMidFraction(-3.0), synth::kMaxLaneTension);
    EXPECT_EQ(tensionForMidFraction(1.0), -synth::kMaxLaneTension);
}

TEST(SegmentBendDrag, AFlatSegmentKeepsItsShape) {
    LaneBendDrag drag(50.0, 50.2, 0.3f, LaneBendKind::Curve, 0.5, 50.0, kWidthPx);
    const auto bend = drag.moveTo(120.0, false);
    EXPECT_EQ(bend.tension, 0.3f);
    EXPECT_FALSE(bend.hold);
    LaneBendDrag held(50.0, 50.0, 0.3f, LaneBendKind::Hold, 0.5, 50.0, kWidthPx);
    EXPECT_TRUE(held.moveTo(10.0, false).hold);
}

// A press never jumps the curve, and a hold keeps the tension it had until it is dragged out of its zone.
TEST(SegmentBendDrag, ThePressLeavesTheCurveAndAHoldKeepsItsTension) {
    const Seg s = makeSeg(false, 120.0);
    const double press = s.curveRow(0.7, 0.5);
    LaneBendDrag drag(s.startY, s.endY, 0.7f, LaneBendKind::Curve, 0.5, press, kWidthPx);
    const auto same = drag.moveTo(press, false);
    EXPECT_NEAR(same.tension, 0.7f, 1e-4f);
    EXPECT_FALSE(same.hold);

    LaneBendDrag held(s.startY, s.endY, 0.4f, LaneBendKind::Hold, 0.5, s.startY, kWidthPx);
    const auto still = held.moveTo(s.startY + 1.0, false);
    EXPECT_TRUE(still.hold) << "inside the 2 px exit";
    EXPECT_EQ(still.tension, 0.4f);
    const auto out = held.moveTo(s.startY + kEndRowSlackPx + kHoldExitPx + 1.0, false);
    EXPECT_FALSE(out.hold);
}

// The sweep: rising and falling segments of several heights, pressed at several beats with several starting tensions,
// the pointer walked a pixel at a time from the press to past the start row, to past the end row and all the way back:
// a Hold from the start row outward, a Jump from the end row outward (each left only kHoldExitPx back), and between
// the zones the curve under the pointer.
TEST(SegmentBendDrag, TheCurveFollowsThePointerEveryPixelAndStepsFromEitherEndRowOutward) {
    int checkedRows = 0;
    for (const bool rising : {true, false})
        for (const double span : {40.0, 120.0, 300.0})
            for (const double xp : {0.2, 0.5, 0.8})
                for (const float t0 : {-2.0f, -1.0f, 0.0f, 1.0f, 2.0f}) {
                    const Seg s = makeSeg(rising, span);
                    const double press = s.curveRow(t0, xp);
                    const std::string where = std::string(rising ? "rising " : "falling ") + std::to_string(span) +
                                              "px xp " + std::to_string(xp) + " t0 " + std::to_string(t0);
                    LaneBendDrag drag(s.startY, s.endY, t0, LaneBendKind::Curve, xp, press, kWidthPx);

                    LaneBendKind expect = LaneBendKind::Curve;
                    double lastY = press;
                    float prevT = t0;
                    bool prevValid = true;
                    int prevDir = 0;
                    // Travel past an end row is not counted: the line is drawn for the row the pointer would be
                    // on had it turned at the end row, so `shift` follows that rebase.
                    double shift = 0.0;
                    const auto visit = [&](double y) {
                        const auto bend = drag.moveTo(y, false);
                        double along = (y + shift - s.startY) * s.sign;
                        if (along < -kHoldExitPx || along > span + kHoldExitPx) {
                            const double clamped = std::clamp(along, -kHoldExitPx, span + kHoldExitPx);
                            shift -= (along - clamped) * s.sign;
                            along = clamped;
                        }
                        const double row = y + shift;
                        const double toward = (y - lastY) * s.sign;
                        if (along < 0.0 || (along <= kEndRowSlackPx && toward < 0.0))
                            expect = LaneBendKind::Hold;
                        else if (along > span || (along >= span - kEndRowSlackPx && toward > 0.0))
                            expect = LaneBendKind::Jump;
                        else if ((expect == LaneBendKind::Hold && along > kEndRowSlackPx + kHoldExitPx) ||
                                 (expect == LaneBendKind::Jump && along < span - kEndRowSlackPx - kHoldExitPx))
                            expect = LaneBendKind::Curve;
                        // A row a rounding error from a threshold may fall either side of it.
                        const double edges[] = {0.0,  kEndRowSlackPx,        kEndRowSlackPx + kHoldExitPx,
                                                span, span - kEndRowSlackPx, span - kEndRowSlackPx - kHoldExitPx};
                        if (std::any_of(std::begin(edges), std::end(edges),
                                        [&](double e) { return std::abs(along - e) < 1e-9; }))
                            expect =
                                bend.hold ? LaneBendKind::Hold : (bend.jump ? LaneBendKind::Jump : LaneBendKind::Curve);
                        ASSERT_EQ(bend.hold, expect == LaneBendKind::Hold)
                            << where << " row " << y << " along " << along;
                        ASSERT_EQ(bend.jump, expect == LaneBendKind::Jump)
                            << where << " row " << y << " along " << along;
                        const int dir = y > lastY ? 1 : (y < lastY ? -1 : 0);
                        if (bend.hold || bend.jump) {
                            EXPECT_EQ(bend.tension, bend.hold ? synth::kMaxLaneTension : -synth::kMaxLaneTension)
                                << where << ": a step carries the limit its curve arrived at";
                            prevValid = false;
                        } else {
                            const bool clamped = std::abs(bend.tension) >= (float)kT - 1e-4f;
                            if (span >= 100.0 && std::abs(along - span / 2.0) <= span / 6.0 && !clamped &&
                                std::abs(xp - 0.5) < 0.25) {
                                // (a) in the middle third of a lane-sized segment the curve at the press beat is where
                                // the pointer is (nearer the ends it eases into the step, SegmentBendDrag.cpp).
                                EXPECT_NEAR(s.curveRow(bend.tension, xp), row, 1.0) << where << " row " << y;
                                ++checkedRows;
                            }
                            // (b) every pixel changes the tension, toward the end value less, toward the start more.
                            const bool prevClamped = std::abs(prevT) >= (float)kT - 1e-4f;
                            // The plateau rows beside an end draw one shape (the limit, or the press's own shape
                            // when the press sat there), so they are not held to it.
                            const double plateau = kEndRowSlackPx + kHoldExitPx;
                            const bool onPlateau = along <= plateau || along >= span - plateau;
                            if (prevValid && !clamped && !prevClamped && !onPlateau && dir == prevDir && dir != 0) {
                                const double towardEnd = dir * s.sign;
                                if (towardEnd > 0.0)
                                    EXPECT_LT(bend.tension, prevT) << where << " row " << y;
                                else
                                    EXPECT_GT(bend.tension, prevT) << where << " row " << y;
                            }
                            prevT = bend.tension;
                            prevValid = true;
                        }
                        prevDir = dir;
                        lastY = y;
                    };
                    // Its own row, so a failed assertion inside visit (which returns early) cannot stall the walk.
                    const auto walkTo = [&](double target) {
                        double y = lastY;
                        const double dir = target >= y ? 1.0 : -1.0;
                        while (std::abs(target - y) > 1.0)
                            visit(y += dir);
                        if (std::abs(target - y) > 1e-6) // not the same row twice
                            visit(target);
                    };
                    walkTo(s.startY - s.sign * 6.0); // out past the start row: a hold
                    walkTo(s.endY + s.sign * 6.0);   // the whole way to past the end row: a jump
                    walkTo(s.startY - s.sign * 6.0); // and all the way back
                    walkTo(press);
                }
    EXPECT_GT(checkedRows, 1000) << "the sweep checked real rows";
}

// Regression test for FRO2292: past the end row the drag only reached tension -3 (x^(1/64)), which on a log lane drew
// a drop part-way, a flat and a second drop. At the end row the segment is a Jump; coming back retraces the curve.
TEST(SegmentBendDrag, AtTheEndRowTheSegmentIsAJump) {
    const Seg s = makeSeg(false, 100.0);
    LaneBendDrag drag(s.startY, s.endY, 0.0f, LaneBendKind::Curve, 0.5, s.curveRow(0.0, 0.5), kWidthPx);
    EXPECT_FALSE(drag.moveTo(s.endY - 1.5, false).jump) << "a pixel and a half short is still the curve";
    EXPECT_TRUE(drag.moveTo(s.endY, false).jump);
    EXPECT_TRUE(drag.moveTo(s.endY + 80.0, false).jump);
    // Of the 80 px past the end row only kHoldExitPx count: coming back the way from the end row to the press is from
    // (nearly) where the pointer turned.
    const auto back = drag.moveTo(s.curveRow(0.0, 0.5) + 80.0 - kHoldExitPx, false);
    EXPECT_FALSE(back.jump);
    EXPECT_NEAR(back.tension, 0.0f, 1e-4f);
}

// The end row and the press offset are fractional and pointer rows whole: a pointer on an end row may sit just under a
// pixel short of it.
TEST(SegmentBendDrag, APointerUnderAPixelShortOfAnEndRowIsOnIt) {
    const Seg s = makeSeg(false, 100.0);
    LaneBendDrag drag(s.startY, s.endY, 0.0f, LaneBendKind::Curve, 0.5, s.curveRow(0.0, 0.5), kWidthPx);
    EXPECT_TRUE(drag.moveTo(s.endY - 0.95, false).jump);
    EXPECT_FALSE(drag.moveTo(s.endY - 3.5, false).jump);
    EXPECT_TRUE(drag.moveTo(s.startY + 0.95, false).hold);
    EXPECT_FALSE(drag.moveTo(s.startY + 3.5, false).hold);
    // Pressed within the slack, a move away from the row keeps the curve.
    LaneBendDrag near(s.startY, s.endY, 0.0f, LaneBendKind::Curve, 0.5, s.curveRow(0.0, 0.5), kWidthPx);
    near.moveTo(s.startY + 0.3, false);
    EXPECT_TRUE(near.moveTo(s.startY + 0.3, false).hold) << "standing still on the row keeps its step";
    const double onTheRow = s.curveRow(2.0, 0.5); // a steep curve passes its press beat a sliver under the start row
    LaneBendDrag pressedNear(s.startY, s.endY, 2.0f, LaneBendKind::Curve, 0.5, onTheRow, kWidthPx);
    EXPECT_FALSE(pressedNear.moveTo(onTheRow + 0.8, false).hold) << "a move away from the row";
}

// The step zone is continuous with the formula at its edge and reaches the maximum at the start row.
TEST(SegmentBendDrag, TheStepZoneIsContinuousAndReachesTheMaximumAtTheStartRow) {
    const Seg s = makeSeg(false, 200.0);
    LaneBendDrag drag(s.startY, s.endY, 0.0f, LaneBendKind::Curve, 0.5, s.curveRow(0.0, 0.5), kWidthPx);
    const double zone = kStepZonePx;
    const float atEdge = drag.moveTo(s.startY + zone + 1e-6, false).tension;
    const float inside = drag.moveTo(s.startY + zone - 1e-6, false).tension;
    EXPECT_NEAR(atEdge, inside, 1e-4f) << "no wall at the edge of the zone";
    EXPECT_NEAR(drag.moveTo(s.startY + 0.01, false).tension, synth::kMaxLaneTension, 0.05f);
    EXPECT_TRUE(drag.moveTo(s.startY, false).hold);
}

// (e) Shift: the pointer's travel counts a tenth.
TEST(SegmentBendDrag, ShiftCountsATenthOfTheTravel) {
    const Seg s = makeSeg(true, 120.0);
    const double press = s.curveRow(0.0, 0.5);
    LaneBendDrag fine(s.startY, s.endY, 0.0f, LaneBendKind::Curve, 0.5, press, kWidthPx);
    LaneBendDrag plain(s.startY, s.endY, 0.0f, LaneBendKind::Curve, 0.5, press, kWidthPx);
    LaneBend a;
    for (int i = 1; i <= 100; ++i)
        a = fine.moveTo(press - i, true);
    const auto b = plain.moveTo(press - 10.0, false);
    EXPECT_NEAR(a.tension, b.tension, 1e-4f);
}

namespace {
// The segment as the lane draws it for a bend, in screen pixels: a column every 2 px from its left point (x 0) to its
// right point (x `width`), the right point's value just before it and its own, so a Hold's edge is drawn at the right
// and a Jump's (the left point, then the first column) at the left. AutomationLaneEditor::curveLine.
drawn_line::Line drawnSegment(const Seg& s, double width, const LaneBend& bend) {
    const int curve = bend.hold   ? static_cast<int>(synth::BreakpointCurve::Hold)
                      : bend.jump ? static_cast<int>(synth::BreakpointCurve::Jump)
                                  : static_cast<int>(synth::BreakpointCurve::Linear);
    const synth::TimelineSnapshot::Point pts[] = {{0.0, 0.0, bend.tension, curve}, {width, 1.0, 0.0f, 1}};
    synth::AutomationCursor cursor{};
    const auto rowAt = [&](double x) {
        return s.startY + (s.endY - s.startY) * synth::AutomationKernel::evaluate(pts, 2, x, 0.0, cursor);
    };
    drawn_line::Line line{{0.0, s.startY}};
    for (double x = 0.0; x < width; x += 2.0)
        line.push_back({x, rowAt(x)});
    line.push_back({width, rowAt(width - 1e-7)});
    line.push_back({width, s.endY});
    return line;
}

LaneBendDrag pixelDrag(const Seg& s, double width, float tension, double xp, double press) {
    return LaneBendDrag(s.startY, s.endY, tension, LaneBendKind::Curve, xp, press, width);
}

// A pixel of pointer travel may move the drawn line by kFewPx, or by kPixelShare times the walk's even share (the whole
// way the line travelled over the pixels walked) when that is more: a short drag to a far step has to move more per
// pixel. The pixel that turns the curve into the step moves it by kEnterPx at most: the lane draws a column every
// 2 px, so the curve drawn as the step still slants across its last column.
constexpr double kFewPx = 3.0;
constexpr double kPixelShare = 3.25;
constexpr double kEnterPx = 3.0;

// The yardstick a pixel's move is held to: kFewPx, or `kSpeedShare` times the side's average when that is more: the
// drawn line's whole way from the press's shape to the end's step spread evenly over the pixels from the press to that
// row. It does not depend on how the drag eases, only on where it starts and where it must arrive.
constexpr double kSpeedShare = 3.25;
double yardstick(const Seg& s, const LaneBend& pressBend, bool toStart, double pixels) {
    LaneBend step;
    step.hold = toStart;
    step.jump = !toStart;
    // The way the drawn line goes from the press's shape through every tension to the limit and onto the step, not the
    // straight gap between the two (a curve bent toward the other end passes the straight line on its way).
    const double limit = toStart ? synth::kMaxLaneTension : -synth::kMaxLaneTension;
    LaneBend at = pressBend;
    auto line = drawnSegment(s, kWidthPx, at);
    double whole = 0.0;
    for (int k = 1; k <= 400; ++k) {
        at.tension = (float)(pressBend.tension + (limit - pressBend.tension) * k / 400.0);
        auto next = drawnSegment(s, kWidthPx, at);
        whole += drawn_line::move(line, next);
        line = std::move(next);
    }
    whole += drawn_line::move(line, drawnSegment(s, kWidthPx, step));
    return std::max(kFewPx, kSpeedShare * whole / std::max(pixels, 1.0)) + 1e-6;
}
} // namespace

// dead-zone-flip, per pixel: from a press anywhere along a rising or falling line (beat fraction 0.05 to 0.95, three
// starting tensions, three heights) to past either end row, every pixel of pointer travel moves the drawn line, none
// by more than the yardstick (an even share of the way, times kSpeedShare), and the pixel that turns the curve into the
// Hold or the Jump moves it by no more than kEnterPx: no blink there.
// Regression test for FRO2292: the bottom never became a step.
// Regression test for FRO2410: the last 8 px before the start row moved the line up to 9 times faster than the rest
// of the drag, and a press near either end of the line bent it in a few pixels.
TEST(SegmentBendDrag, EveryPixelToEitherEndRowMovesTheShapeByAtMostItsShareAndEntersTheStepSmoothly) {
    for (const bool rising : {true, false})
        for (const double span : {40.0, 120.0, 300.0})
            for (const double xp : {0.05, 0.1, 0.2, 0.35, 0.5, 0.65, 0.8, 0.9, 0.95})
                for (const float t0 : {-2.0f, 0.0f, 2.0f})
                    for (const bool toStart : {true, false}) {
                        const Seg s = makeSeg(rising, span);
                        const double press = s.curveRow(t0, xp);
                        const double target = toStart ? s.startY : s.endY;
                        if (std::abs(target - press) < kEndRowSlackPx + kHoldExitPx + 2.0)
                            continue; // pressed on the row's own plateau: nothing to walk
                        const std::string where = std::string(rising ? "rising " : "falling ") + std::to_string(span) +
                                                  "px xp " + std::to_string(xp) + " t0 " + std::to_string(t0) +
                                                  (toStart ? " to the start" : " to the end");
                        LaneBendDrag drag(s.startY, s.endY, t0, LaneBendKind::Curve, xp, press, kWidthPx);
                        const auto pressBend = drag.moveTo(press, false);
                        const double yard = yardstick(s, pressBend, toStart, std::abs(target - press));
                        const double dir = target >= press ? 1.0 : -1.0;
                        auto before = drawnSegment(s, kWidthPx, pressBend);
                        bool stepped = false;
                        for (double y = press + dir; dir > 0 ? y <= target + 4.0 * dir : y >= target + 4.0 * dir;
                             y += dir) {
                            const auto bend = drag.moveTo(y, false);
                            const auto now = drawnSegment(s, kWidthPx, bend);
                            const double moved = drawn_line::move(before, now);
                            const bool entering = (bend.hold || bend.jump) && !stepped;
                            const double fromRow = std::abs(target - y) * (dir * (target - y) >= 0.0 ? 1.0 : -1.0);
                            if (entering)
                                EXPECT_LE(moved, kEnterPx) << where << " row " << y << ": the step blinked";
                            else
                                EXPECT_LE(moved, yard) << where << " row " << y;
                            if (!stepped && fromRow > kEndRowSlackPx + kHoldExitPx)
                                EXPECT_GT(moved, 1e-7) << where << " row " << y << ": a pixel that moved nothing";
                            stepped = stepped || bend.hold || bend.jump;
                            before = now;
                        }
                        EXPECT_TRUE(stepped) << where << ": the end row makes the step";
                        const auto last = drag.moveTo(target, false);
                        EXPECT_EQ(last.hold, toStart) << where;
                        EXPECT_EQ(last.jump, !toStart) << where;
                    }
}

// dead-zone-flip, reversal: parked on either end row, or 5 or 40 px past it (some of that with Shift held), the way
// back leaves the step within 5 px and from then on every pixel moves the drawn line, none by more than
// the yardstick.
// Regression test for FRO2410: the drag counted the pointer's travel past the end row, so coming back first walked
// that overshoot with nothing moving, then the line moved a whole stretch at once.
TEST(SegmentBendDrag, ReversingFromOnOrPastEitherEndRowMovesTheShapeAtOnceAndEvenly) {
    for (const bool rising : {true, false})
        for (const double span : {40.0, 120.0, 300.0})
            for (const double xp : {0.05, 0.2, 0.5, 0.8, 0.95})
                for (const bool toStart : {true, false})
                    for (const double overshoot : {0.0, 5.0, 40.0})
                        for (const bool fineWhileParked : {false, true}) {
                            const Seg s = makeSeg(rising, span);
                            const double press = s.curveRow(0.0, xp);
                            const double row = toStart ? s.startY : s.endY;
                            if (std::abs(row - press) < kEndRowSlackPx + kHoldExitPx + 2.0)
                                continue;
                            const std::string where = std::string(rising ? "rising " : "falling ") +
                                                      std::to_string(span) + "px xp " + std::to_string(xp) +
                                                      (toStart ? " start" : " end") + " past " +
                                                      std::to_string(overshoot) + (fineWhileParked ? " shift" : "");
                            LaneBendDrag drag(s.startY, s.endY, 0.0f, LaneBendKind::Curve, xp, press, kWidthPx);
                            const auto pressBend = drag.moveTo(press, false);
                            const double yard = yardstick(s, pressBend, toStart, std::abs(row - press));
                            const double out = row >= press ? 1.0 : -1.0;
                            double y = press;
                            while (std::abs(row - y) > 0.5)
                                drag.moveTo(y += out, false);
                            // Past the row: plain pixels, then (with Shift) ten times as many fine ones.
                            for (int i = 0; i < (int)overshoot; ++i)
                                drag.moveTo(y += out, false);
                            if (fineWhileParked)
                                for (int i = 0; i < 10 * (int)overshoot; ++i)
                                    drag.moveTo(y += out, true);
                            auto before = drawnSegment(s, kWidthPx, drag.moveTo(y, false));
                            ASSERT_TRUE(toStart ? drag.moveTo(y, false).hold : drag.moveTo(y, false).jump) << where;
                            bool left = false;
                            for (int i = 1; i <= 10; ++i) {
                                const auto bend = drag.moveTo(y -= out, false);
                                const auto now = drawnSegment(s, kWidthPx, bend);
                                const double moved = drawn_line::move(before, now);
                                const bool step = bend.hold || bend.jump;
                                if (i > (int)(kEndRowSlackPx + 2.0 * kHoldExitPx))
                                    EXPECT_FALSE(step) << where << " pixel " << i << " back: still the step";
                                if (left)
                                    EXPECT_GT(moved, 1e-7) << where << " pixel " << i << " back moved nothing";
                                EXPECT_LE(moved, step || !left ? kEnterPx + yard : yard)
                                    << where << " pixel " << i << " back";
                                left = left || !step;
                                before = now;
                            }
                        }
}

// A hand resting on an end row trembles: 30 events of +-2 px around the row keep the one shape it reached (the step's
// hysteresis), and +-3 px only ever shows that end's step or the curve at its limit beside it, never the other end's
// step and never a shape in between.
TEST(SegmentBendDrag, JitterOnAnEndRowKeepsItsShapeAndNeverShowsTheOtherEnd) {
    for (const bool rising : {true, false})
        for (const bool atStart : {true, false})
            for (const double amp : {2.0, 3.0}) {
                const Seg s = makeSeg(rising, 120.0);
                const double press = s.curveRow(0.0, 0.5);
                LaneBendDrag drag(s.startY, s.endY, 0.0f, LaneBendKind::Curve, 0.5, press, kWidthPx);
                const double row = atStart ? s.startY : s.endY;
                const double dir = row >= press ? 1.0 : -1.0;
                for (double y = press; dir > 0 ? y < row : y > row; y += dir)
                    drag.moveTo(y, false);
                const auto onRow = drag.moveTo(row, false);
                ASSERT_TRUE(atStart ? onRow.hold : onRow.jump);
                int flips = 0;
                bool wasStep = true;
                for (int i = 0; i < 30; ++i) {
                    const double y = row + (i % 2 == 0 ? amp : -amp) * (i % 4 < 2 ? 1.0 : 0.5);
                    const auto bend = drag.moveTo(y, false);
                    const std::string where = std::string(rising ? "rising" : "falling") +
                                              (atStart ? " start" : " end") + " amp " + std::to_string(amp) +
                                              " event " + std::to_string(i);
                    EXPECT_FALSE(atStart ? bend.jump : bend.hold) << where << ": the other end's step";
                    // The curve beside the step is drawn within a few pixels of it.
                    EXPECT_LE(drawn_line::move(drawnSegment(s, kWidthPx, bend), drawnSegment(s, kWidthPx, onRow)),
                              kEnterPx + kFewPx)
                        << where << ": a shape far from the step";
                    const bool step = atStart ? bend.hold : bend.jump;
                    flips += step != wasStep ? 1 : 0;
                    wasStep = step;
                }
                if (amp <= kHoldExitPx)
                    EXPECT_EQ(flips, 0) << (rising ? "rising" : "falling") << (atStart ? " start" : " end");
            }
}

// dead-zone-flip, in drawn pixels: from a press anywhere along a rising or falling line (beat fraction 0.05 to 0.95,
// three heights, three widths) to past either end row, no pixel of pointer travel moves the drawn line by more than a
// few pixels (or its even share), and the pixel that hands the curve over to the Hold or the Jump moves it by no more
// than kEnterPx: the line rests into the step.
// Regression test for FRO2488: at the hand-over the curve at the tension limit (x^64) still had a rounded corner where
// the step is square, and the last pixel squared it: up to 46 px of drawn movement in one pixel (16 px for a 120 x 320
// px falling segment into the Hold, 10 px into the Jump: the Hold's corner scales with the segment's width), and the
// pixels just before it moved up to 2.3 times the bound; the guard measured the shape's area, which hid both.
TEST(SegmentBendDrag, EveryPixelToEitherEndRowMovesTheDrawnLineAFewPixelsAndTheStepArrivesWithoutAJump) {
    for (const bool rising : {true, false})
        for (const double span : {40.0, 120.0, 300.0})
            for (const double width : {80.0, 320.0, 960.0})
                for (const double xp : {0.05, 0.2, 0.35, 0.5, 0.65, 0.8, 0.95})
                    for (const bool toStart : {true, false}) {
                        const Seg s = makeSeg(rising, span);
                        const double press = s.curveRow(0.0f, xp);
                        const double target = toStart ? s.startY : s.endY;
                        if (std::abs(target - press) < kEndRowSlackPx + kHoldExitPx + 2.0)
                            continue;
                        const std::string where = std::string(rising ? "rising " : "falling ") +
                                                  std::to_string((int)span) + "x" + std::to_string((int)width) +
                                                  "px xp " + std::to_string(xp) + (toStart ? " to Hold" : " to Jump");
                        auto drag = pixelDrag(s, width, 0.0f, xp, press);
                        auto before = drawnSegment(s, width, drag.moveTo(press, false));
                        const double pixels = std::abs(target - press);
                        const double dir = target >= press ? 1.0 : -1.0;
                        double worst = 0.0, worstRow = 0.0, entered = -1.0, enteredRow = 0.0, travelled = 0.0;
                        bool stepped = false;
                        for (double y = press + dir; dir > 0 ? y <= target + 4.0 : y >= target - 4.0; y += dir) {
                            const auto bend = drag.moveTo(y, false);
                            const auto now = drawnSegment(s, width, bend);
                            const double moved = drawn_line::move(before, now);
                            travelled += moved;
                            if ((bend.hold || bend.jump) && !stepped) {
                                entered = moved;
                                enteredRow = y;
                            } else if (moved > worst) {
                                worst = moved;
                                worstRow = y;
                            }
                            stepped = stepped || bend.hold || bend.jump;
                            before = now;
                        }
                        EXPECT_TRUE(stepped) << where;
                        EXPECT_LE(entered, kEnterPx) << where << ": the step snapped in at row " << enteredRow;
                        const double bound = std::max(kFewPx, kPixelShare * travelled / pixels);
                        EXPECT_LE(worst, bound) << where << ": row " << worstRow << " moved the line";
                    }
}
