// The cable curve's direction rule: p1 is the output end and leaves heading right, p2 is the input
// end and is entered heading right (from the left) -- backward and near-vertical cables loop with a bounded
// handle instead of leaving over their own card or arriving from below.

#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/JackInset.h"
#include "UI/Layout/CableCurve.h"
#include <gtest/gtest.h>

namespace {

struct Cubic {
    juce::Point<float> start, c1, c2, end;
};

Cubic readCubic(const juce::Path& path) {
    Cubic out;
    int cubics = 0;
    for (juce::Path::Iterator it(path); it.next();) {
        if (it.elementType == juce::Path::Iterator::startNewSubPath)
            out.start = {it.x1, it.y1};
        else if (it.elementType == juce::Path::Iterator::cubicTo) {
            out.c1 = {it.x1, it.y1};
            out.c2 = {it.x2, it.y2};
            out.end = {it.x3, it.y3};
            ++cubics;
        }
    }
    EXPECT_EQ(cubics, 1) << "a cable is exactly one cubic";
    return out;
}

} // namespace

TEST(CablePathDirection, BackwardCableLeavesRightAndArrivesFromTheLeft) {
    const auto c = readCubic(GraphEditor::buildCablePath({500.0f, 100.0f}, {100.0f, 300.0f}));
    EXPECT_GT(c.c1.x, c.start.x) << "leaves the output heading right, not left over its own card";
    EXPECT_LT(c.c2.x, c.end.x) << "arrives at the input from its left";
    EXPECT_LE(c.c1.x - c.start.x, synth::ui::kCableMaxBackHandle) << "the loop stays bounded";
    EXPECT_LE(c.end.x - c.c2.x, synth::ui::kCableMaxBackHandle);
}

TEST(CablePathDirection, BackwardCableLoopIsVisibleOutOfTheOutput) {
    // An LFO's CV output feeding a module ~800 px to its left and 250 px up: the cable must visibly swing
    // right of the jack before turning back, not leave with a hook too small to read.
    const juce::Point<float> out(920.0f, 387.0f), in(110.0f, 138.0f);
    const auto bounds = GraphEditor::buildCablePath(out, in).getBounds();
    EXPECT_GE(bounds.getRight(), out.x + 25.0f);
    EXPECT_LE(bounds.getX(), in.x - 25.0f);
}

TEST(CablePathDirection, ShortForwardHopDoesNotOvershootIntoAKink) {
    // A macro's interior jack to a member's jack ~30 px right and 44 px down: the handles must not cross
    // past the opposite end (the minimum handle is capped at half the vertical gap).
    const auto c = readCubic(GraphEditor::buildCablePath({0.0f, 0.0f}, {30.0f, 44.0f}));
    EXPECT_LE(c.c1.x, c.end.x);
    EXPECT_GE(c.c2.x, c.start.x);
    EXPECT_GT(c.c1.x, c.start.x) << "still leaves heading right";
}

TEST(CablePathDirection, VeryFarBackwardCableIsBounded) {
    const auto c = readCubic(GraphEditor::buildCablePath({6000.0f, 0.0f}, {1000.0f, 0.0f}));
    EXPECT_FLOAT_EQ(c.c1.x, 6000.0f + synth::ui::kCableMaxBackHandle);
    EXPECT_FLOAT_EQ(c.c2.x, 1000.0f - synth::ui::kCableMaxBackHandle);
}

TEST(CablePathDirection, NearVerticalCableStillLeavesAndEntersHorizontally) {
    for (const float dx : {0.0f, 1.0f, -1.0f, 30.0f}) {
        const auto c = readCubic(GraphEditor::buildCablePath({200.0f, 50.0f}, {200.0f + dx, 400.0f}));
        EXPECT_GE(c.c1.x, c.start.x + synth::ui::kCableMinHandle) << "dx=" << dx;
        EXPECT_LE(c.c2.x, c.end.x - synth::ui::kCableMinHandle) << "dx=" << dx;
        EXPECT_FLOAT_EQ(c.c1.y, c.start.y);
        EXPECT_FLOAT_EQ(c.c2.y, c.end.y);
    }
}

TEST(CablePathDirection, FarForwardCableKeepsTheOriginalCurve) {
    const auto c = readCubic(GraphEditor::buildCablePath({100.0f, 20.0f}, {500.0f, 300.0f}));
    EXPECT_FLOAT_EQ(c.c1.x, 300.0f) << "p1.x + dx/2";
    EXPECT_FLOAT_EQ(c.c2.x, 300.0f) << "p2.x - dx/2";
    EXPECT_FLOAT_EQ(c.c1.y, 20.0f);
    EXPECT_FLOAT_EQ(c.c2.y, 300.0f);

    // The threshold: exactly 2 * kMin is still the original formula.
    const float dx = 2.0f * synth::ui::kCableMinHandle;
    const auto edge = readCubic(GraphEditor::buildCablePath({0.0f, 0.0f}, {dx, 10.0f}));
    EXPECT_FLOAT_EQ(edge.c1.x, dx * 0.5f);
    EXPECT_FLOAT_EQ(edge.c2.x, dx * 0.5f);
}

TEST(CablePathDirection, GraphEditorAndTheSharedCurveAgree) {
    const juce::Point<float> a(12.0f, 34.0f), b(-80.0f, 90.0f);
    const auto viaEditor = readCubic(GraphEditor::buildCablePath(a, b));
    const auto viaShared = readCubic(synth::ui::makeCablePath(a, b));
    EXPECT_EQ(viaEditor.c1, viaShared.c1);
    EXPECT_EQ(viaEditor.c2, viaShared.c2);
}

// Regression test for FRO1472: a backward cable's loops lay outside its paint box, so the 30 Hz tick never repainted
// the flow dots there and they stayed on screen at an old phase.
TEST(CablePaintBounds, HoldsTheWholeDrawnPathOfEveryCable) {
    const std::pair<juce::Point<float>, juce::Point<float>> cables[] = {
        {{1270.0f, 346.0f}, {748.5f, 692.5f}}, // backward, far apart
        {{400.0f, 100.0f}, {380.0f, 300.0f}},  // backward, short
        {{100.0f, 100.0f}, {140.0f, 400.0f}},  // forward, near vertical
        {{100.0f, 100.0f}, {700.0f, 120.0f}},  // forward, long
        {{100.0f, 100.0f}, {100.0f, 100.0f}},  // zero length
    };
    for (const auto& [p1, p2] : cables) {
        const auto drawn = synth::ui::makeCablePath(p1, p2).getBounds();
        const auto box = synth::ui::cablePaintBounds(p1, p2);
        EXPECT_TRUE(box.contains(drawn.expanded(synth::ui::kCablePaintMargin - 0.5f)))
            << p1.toString() << " -> " << p2.toString() << ": box " << box.toString() << ", path " << drawn.toString();
    }
}

// Regression test for FRO2390: the canvas clipped a backward cable into a card at the wall; its loop must stay
// inside. Sweeps input jacks near the wall against many outputs, and checks the shape never jumps as a card moves.
TEST(CablePathWall, NoCableIsDrawnLeftOfTheCanvasWall) {
    // A card at the wall puts its input jack synth::ui::kJackInset from it; nothing rests closer.
    for (float endX = static_cast<float>(synth::ui::kJackInset); endX <= 400.0f; endX += 2.0f) {
        for (float startX = 0.0f; startX <= 900.0f; startX += 30.0f) {
            const juce::Point<float> p1(std::max(startX, synth::ui::kCableWallInset), 100.0f), p2(endX, 420.0f);
            const auto path = synth::ui::makeCablePath(p1, p2);
            juce::PathFlatteningIterator it(path, {}, 0.1f);
            float left = p1.x;
            while (it.next())
                left = std::min({left, it.x1, it.x2});
            ASSERT_GE(left, synth::ui::kCableWallInset - 0.5f) << p1.toString() << " -> " << p2.toString();
            const float moved = synth::ui::cableEndHandle(p1, p2.translated(1.0f, 0.0f));
            ASSERT_LT(std::abs(moved - synth::ui::cableEndHandle(p1, p2)), 12.0f)
                << "handle jumps at " << p1.toString() << " -> " << p2.toString();
        }
    }
}

TEST(CablePathWall, ACableAwayFromTheWallKeepsItsShape) {
    const juce::Point<float> p1(900.0f, 100.0f), p2(600.0f, 400.0f);
    EXPECT_FLOAT_EQ(synth::ui::cableEndHandle(p1, p2), synth::ui::cableHandle(p1, p2));
}
