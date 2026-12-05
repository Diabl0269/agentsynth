// CurveModelTests.cpp
// Tests for the headless half of the reusable breakpoint curve editor. synth::ui::CurveModel, the data and edit model:
// node/segment bookkeeping, bend shaping, Fixed-mode ripple x-edits, Free-mode add/remove/reorder. Then
// synth::ui::CurveEditorGeometry, its pixel mapping: round trips, the zero-duration plateau, hit-testing priority and
// ties, bend handles and the playhead.

#include "CurveEditorTestHelpers.h"
#include "Modules/Envelope/EnvelopeGenerator.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorGeometry.h"
#include "UI/ModuleViews/CurveEditor/CurveModel.h"
#include <gtest/gtest.h>

using namespace synth::ui;
using namespace synth::ui::test;

// ---------------------------------------------------------------------------
// Construction / basic bookkeeping
// ---------------------------------------------------------------------------

TEST(CurveModelTest, EnvelopeTopologyHasFiveNodesAndFourSegments) {
    const auto model = buildEnvelopeModel();
    EXPECT_EQ(model.getNumNodes(), 5);
    EXPECT_EQ(model.getNumSegments(), 4);
    EXPECT_DOUBLE_EQ(model.getMinX(), 0.0);
}

TEST(CurveModelTest, SegmentDurationMatchesStageTimes) {
    EnvelopeShape shape;
    shape.attack = 0.01;
    shape.hold = 0.02;
    shape.decay = 0.3;
    shape.release = 0.5;
    const auto model = buildEnvelopeModel(shape);
    EXPECT_NEAR(model.segmentDuration(kAttackSeg), 0.01, 1e-12);
    EXPECT_NEAR(model.segmentDuration(kHoldSeg), 0.02, 1e-12);
    EXPECT_NEAR(model.segmentDuration(kDecaySeg), 0.3, 1e-12);
    EXPECT_NEAR(model.segmentDuration(kReleaseSeg), 0.5, 1e-12);
}

TEST(CurveModelTest, ValueAtMatchesEnvelopeGeneratorShapeExactly) {
    EnvelopeShape shape;
    shape.decayBend = 0.65f;
    auto model = buildEnvelopeModel(shape);

    for (float progress : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        const float start = model.getNode(kSustain - 1).y; // hold-end level (1.0)
        const float end = model.getNode(kSustain).y;       // sustain level
        const float expected = start + (end - start) * synth::EnvelopeGenerator::shape(progress, shape.decayBend);
        EXPECT_FLOAT_EQ(model.valueAt(kDecaySeg, progress), expected);
    }
}

TEST(CurveModelTest, ValueAtEndpointsAreExactRegardlessOfBend) {
    auto model = buildEnvelopeModel();
    model.setBend(kDecaySeg, 0.9f);
    EXPECT_FLOAT_EQ(model.valueAt(kDecaySeg, 0.0f), model.getNode(kHoldEnd).y);
    EXPECT_FLOAT_EQ(model.valueAt(kDecaySeg, 1.0f), model.getNode(kSustain).y);
}

// ---------------------------------------------------------------------------
// Bend get/set/bendable
// ---------------------------------------------------------------------------

TEST(CurveModelTest, SetBendClampsToUnitRange) {
    auto model = buildEnvelopeModel();
    model.setBend(kDecaySeg, 5.0f);
    EXPECT_FLOAT_EQ(model.getBend(kDecaySeg), 1.0f);
    model.setBend(kDecaySeg, -5.0f);
    EXPECT_FLOAT_EQ(model.getBend(kDecaySeg), -1.0f);
}

TEST(CurveModelTest, HoldSegmentIsNotBendableByConstruction) {
    const auto model = buildEnvelopeModel();
    EXPECT_FALSE(model.isBendable(kHoldSeg));
    EXPECT_TRUE(model.isBendable(kAttackSeg));
}

// ---------------------------------------------------------------------------
// Fixed mode: ripple x-edit
// ---------------------------------------------------------------------------

TEST(CurveModelTest, FixedDragAttackPeakRightLengthensAttackAndShiftsLaterNodesBySameDelta) {
    auto model = buildEnvelopeModel();
    const double holdEndBefore = model.getNode(kHoldEnd).x;
    const double sustainBefore = model.getNode(kSustain).x;
    const double releaseEndBefore = model.getNode(kReleaseEnd).x;
    const double holdDurationBefore = model.segmentDuration(kHoldSeg);
    const double decayDurationBefore = model.segmentDuration(kDecaySeg);
    const double releaseDurationBefore = model.segmentDuration(kReleaseSeg);

    const double newAttackTime = model.getNode(kAttackPeak).x + 0.05; // +50ms
    const auto result = model.setNodeX(kAttackPeak, newAttackTime);

    EXPECT_EQ(result.newIndex, kAttackPeak) << "Fixed mode never changes a node's index";
    EXPECT_NEAR(model.getNode(kAttackPeak).x, newAttackTime, 1e-12);
    EXPECT_NEAR(model.segmentDuration(kAttackSeg), newAttackTime, 1e-12);

    const double delta = 0.05;
    EXPECT_NEAR(model.getNode(kHoldEnd).x, holdEndBefore + delta, 1e-9);
    EXPECT_NEAR(model.getNode(kSustain).x, sustainBefore + delta, 1e-9);
    EXPECT_NEAR(model.getNode(kReleaseEnd).x, releaseEndBefore + delta, 1e-9);

    // Later segment durations are preserved -- only the attack segment actually changed length.
    EXPECT_NEAR(model.segmentDuration(kHoldSeg), holdDurationBefore, 1e-9);
    EXPECT_NEAR(model.segmentDuration(kDecaySeg), decayDurationBefore, 1e-9);
    EXPECT_NEAR(model.segmentDuration(kReleaseSeg), releaseDurationBefore, 1e-9);
}

TEST(CurveModelTest, FixedDragClampsToMinMaxSegmentConstraints) {
    std::vector<CurveNode> nodes(3);
    nodes[0] = CurveNode{0.0, 0.0f, false, false};
    nodes[1] = CurveNode{0.1, 1.0f, true, true, /*minSegment*/ 0.02, /*maxSegment*/ 0.2, 0.0f, 1.0f};
    nodes[2] = CurveNode{0.5, 0.0f, true, false};
    CurveModel model(CurveMode::Fixed);
    model.setNodes(nodes);

    // Below minSegment: clamps to prevX + minSegment.
    model.setNodeX(1, 0.005);
    EXPECT_NEAR(model.getNode(1).x, 0.02, 1e-9);

    // Above maxSegment: clamps to prevX + maxSegment.
    model.setNodeX(1, 10.0);
    EXPECT_NEAR(model.getNode(1).x, 0.2, 1e-9);
}

TEST(CurveModelTest, FixedYIgnoredWhenNotYMovable) {
    auto model = buildEnvelopeModel();
    ASSERT_FALSE(model.getNode(kAttackPeak).yMovable);
    model.setNodeY(kAttackPeak, 0.2f);
    EXPECT_FLOAT_EQ(model.getNode(kAttackPeak).y, 1.0f) << "attack peak's level is pinned at 1.0";
}

TEST(CurveModelTest, FixedSustainNodeXAndYBothApply) {
    auto model = buildEnvelopeModel();
    const double releaseEndBefore = model.getNode(kReleaseEnd).x;
    const double releaseDurationBefore = model.segmentDuration(kReleaseSeg);

    const double newSustainX = model.getNode(kSustain).x + 0.03;
    model.setNodeX(kSustain, newSustainX);
    model.setNodeY(kSustain, 0.7f);

    EXPECT_NEAR(model.getNode(kSustain).x, newSustainX, 1e-9);
    EXPECT_FLOAT_EQ(model.getNode(kSustain).y, 0.7f);
    // Release-end shifts by the same delta, preserving the release segment's own duration.
    EXPECT_NEAR(model.getNode(kReleaseEnd).x, releaseEndBefore + 0.03, 1e-9);
    EXPECT_NEAR(model.segmentDuration(kReleaseSeg), releaseDurationBefore, 1e-9);
}

TEST(CurveModelTest, FixedOriginXIsPinnedAndNeverMoves) {
    auto model = buildEnvelopeModel();
    const auto result = model.setNodeX(kOrigin, 0.5);
    EXPECT_EQ(result.newIndex, kOrigin);
    EXPECT_DOUBLE_EQ(model.getNode(kOrigin).x, 0.0);
}

// ---------------------------------------------------------------------------
// Free mode: add / remove / reorder
// ---------------------------------------------------------------------------

namespace {
CurveModel buildFreeModel() {
    CurveModel model(CurveMode::Free);
    std::vector<CurveNode> nodes(3);
    nodes[0] = CurveNode{0.0, 0.0f, false, true};
    nodes[1] = CurveNode{0.5, 0.5f, true, true};
    nodes[2] = CurveNode{1.0, 1.0f, false, true};
    model.setNodes(nodes);
    return model;
}
} // namespace

TEST(CurveModelTest, FreeAddPointInsertsAtSortedPosition) {
    auto model = buildFreeModel();
    model.setBend(0, 0.4f); // the segment (0 -> 1) being split

    const int newIndex = model.addPoint(0.25, 0.3f);

    EXPECT_EQ(newIndex, 1);
    EXPECT_EQ(model.getNumNodes(), 4);
    EXPECT_DOUBLE_EQ(model.getNode(1).x, 0.25);
    EXPECT_FLOAT_EQ(model.getNode(1).y, 0.3f);
    // Both halves of the split segment keep the original bend.
    EXPECT_FLOAT_EQ(model.getBend(0), 0.4f);
    EXPECT_FLOAT_EQ(model.getBend(1), 0.4f);
}

TEST(CurveModelTest, AddPointStopsAtTheNodeCap) {
    CurveModel model(CurveMode::Free);
    std::vector<CurveNode> nodes((size_t)CurveModel::kMaxNodes);
    for (int i = 0; i < CurveModel::kMaxNodes; ++i)
        nodes[(size_t)i] = CurveNode{(double)i / (CurveModel::kMaxNodes - 1), 0.5f, true, true};
    model.setNodes(nodes);
    ASSERT_EQ(model.getNumNodes(), CurveModel::kMaxNodes);

    EXPECT_EQ(model.addPoint(0.123, 0.2f), -1) << "a full curve refuses another point";
    EXPECT_EQ(model.getNumNodes(), CurveModel::kMaxNodes);

    ASSERT_TRUE(model.removePoint(10));
    EXPECT_GE(model.addPoint(0.123, 0.2f), 0) << "one slot freed, one point accepted";
    EXPECT_EQ(model.getNumNodes(), CurveModel::kMaxNodes);
}

TEST(CurveModelTest, FreeRemovePointRefusesPinnedNode) {
    auto model = buildFreeModel();
    ASSERT_FALSE(model.getNode(0).xMovable);
    EXPECT_FALSE(model.canRemovePoint(0));
    EXPECT_FALSE(model.removePoint(0));
    EXPECT_EQ(model.getNumNodes(), 3);
}

TEST(CurveModelTest, FreeRemovePointRefusesBelowTwoNodes) {
    CurveModel model(CurveMode::Free);
    std::vector<CurveNode> nodes(2);
    nodes[0] = CurveNode{0.0, 0.0f, true, true};
    nodes[1] = CurveNode{1.0, 1.0f, true, true};
    model.setNodes(nodes);

    EXPECT_FALSE(model.canRemovePoint(0));
    EXPECT_FALSE(model.removePoint(0));
    EXPECT_EQ(model.getNumNodes(), 2);
}

TEST(CurveModelTest, FreeRemovePointRemovesAMovableMiddleNode) {
    auto model = buildFreeModel();
    EXPECT_TRUE(model.removePoint(1));
    EXPECT_EQ(model.getNumNodes(), 2);
}

TEST(CurveModelTest, FreePassingDragAcrossNeighbourReordersAndReportsNewIndex) {
    CurveModel model(CurveMode::Free);
    std::vector<CurveNode> nodes(4);
    nodes[0] = CurveNode{0.0, 0.0f, true, true};
    nodes[1] = CurveNode{0.3, 0.3f, true, true};
    nodes[2] = CurveNode{0.6, 0.6f, true, true};
    nodes[3] = CurveNode{1.0, 1.0f, true, true};
    model.setNodes(nodes);

    // Drag node 1 (x=0.3) past node 2 (x=0.6) to x=0.8.
    const auto result = model.setNodeX(1, 0.8, true);

    EXPECT_EQ(result.newIndex, 2);
    // Post-sort order by x: 0, 0.6, 0.8, 1.0.
    EXPECT_DOUBLE_EQ(model.getNode(0).x, 0.0);
    EXPECT_DOUBLE_EQ(model.getNode(1).x, 0.6);
    EXPECT_DOUBLE_EQ(model.getNode(2).x, 0.8);
    EXPECT_DOUBLE_EQ(model.getNode(3).x, 1.0);
}

// Regression test for FRO2011: a dragged dot jumped past its neighbour and re-sorted.
TEST(CurveModelTest, FreeDragStopsAtTheNeighbourAndKeepsItsIndex) {
    CurveModel model(CurveMode::Free);
    model.setNodes({CurveNode{0.0, 0.0f, true, true}, CurveNode{0.3, 0.3f, true, true},
                    CurveNode{0.6, 0.6f, true, true}, CurveNode{1.0, 1.0f, true, true}});
    EXPECT_EQ(model.setNodeX(1, 0.8).newIndex, 1);
    EXPECT_DOUBLE_EQ(model.getNode(1).x, 0.6) << "stops on the neighbour's x (a vertical step)";
    EXPECT_DOUBLE_EQ(model.getNode(2).x, 0.6);
    EXPECT_EQ(model.setNodeX(2, 0.1).newIndex, 2);
    EXPECT_DOUBLE_EQ(model.getNode(2).x, 0.6) << "node 2 now stops at node 1 going left";
    EXPECT_EQ(model.setNodeX(1, 0.45).newIndex, 1);
    EXPECT_DOUBLE_EQ(model.getNode(1).x, 0.45);
}

TEST(CurveModelTest, FreeDragClampsToModelRange) {
    auto model = buildFreeModel();
    model.setNodeX(1, 5.0); // far past the last node
    EXPECT_DOUBLE_EQ(model.getNode(1).x, model.getMaxX());
    model.setNodeX(1, -5.0); // far before the first node
    EXPECT_DOUBLE_EQ(model.getNode(1).x, model.getMinX());
}

TEST(CurveModelTest, CanRemovePointFalseOutsideFreeMode) {
    const auto model = buildEnvelopeModel();
    EXPECT_FALSE(model.canRemovePoint(kSustain));
}

// ---------------------------------------------------------------------------
// CurveEditorGeometry
// ---------------------------------------------------------------------------

namespace {
constexpr float kWidth = 400.0f;
constexpr float kHeight = 200.0f;
const juce::Rectangle<float> kBounds{0.0f, 0.0f, kWidth, kHeight};
} // namespace

// ---------------------------------------------------------------------------
// time/level <-> pixel round trips
// ---------------------------------------------------------------------------

TEST(CurveEditorGeometryTest, LevelPixelRoundTrips) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);
    for (float level : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f}) {
        const float y = geometry.yForLevel(level);
        EXPECT_NEAR(geometry.levelForY(y), level, 1e-4f);
    }
}

TEST(CurveEditorGeometryTest, LevelZeroAndOneAreNotClippedAgainstEdges) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);
    EXPECT_LT(geometry.yForLevel(1.0f), kBounds.getBottom());
    EXPECT_GT(geometry.yForLevel(1.0f), kBounds.getY());
    EXPECT_LT(geometry.yForLevel(0.0f), kBounds.getBottom());
    EXPECT_GT(geometry.yForLevel(0.0f), kBounds.getY());
}

TEST(CurveEditorGeometryTest, TimePixelRoundTripsWithinEachNode) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);
    for (int i = 0; i < model.getNumNodes(); ++i) {
        const double time = model.getNode(i).x;
        const float x = geometry.xForTime(time);
        EXPECT_NEAR(geometry.timeForX(x), time, 1e-6) << "node " << i;
    }
}

TEST(CurveEditorGeometryTest, TimePixelRoundTripsMidSegment) {
    EnvelopeShape shape;
    shape.hold = 0.02; // give the decay segment real width to sample mid-segment points from
    const auto model = buildEnvelopeModel(shape);
    const CurveEditorGeometry geometry(model, kBounds);

    const double midDecayTime = (model.getNode(kHoldEnd).x + model.getNode(kSustain).x) * 0.5;
    const float x = geometry.xForTime(midDecayTime);
    EXPECT_NEAR(geometry.timeForX(x), midDecayTime, 1e-6);
    // Strictly between the segment's endpoints in pixel space.
    EXPECT_GT(x, geometry.xForTime(model.getNode(kHoldEnd).x));
    EXPECT_LT(x, geometry.xForTime(model.getNode(kSustain).x));
}

// ---------------------------------------------------------------------------
// Zero-duration segment: the 12px display plateau
// ---------------------------------------------------------------------------

TEST(CurveEditorGeometryTest, ZeroDurationSegmentRendersExactly12PxPlateau) {
    const auto model = buildEnvelopeModel(); // default shape.hold == 0.0
    ASSERT_DOUBLE_EQ(model.segmentDuration(kHoldSeg), 0.0);
    const CurveEditorGeometry geometry(model, kBounds);

    const float attackPeakX = geometry.nodePosition(kAttackPeak).x;
    const float holdEndX = geometry.nodePosition(kHoldEnd).x;
    EXPECT_FLOAT_EQ(holdEndX - attackPeakX, CurveEditorGeometry::kZeroSegmentPx);
}

TEST(CurveEditorGeometryTest, ZeroDurationSegmentHasNoBendHandle) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);
    EXPECT_FALSE(geometry.bendHandlePosition(kHoldSeg).has_value());
}

TEST(CurveEditorGeometryTest, TimeForXInsideZeroWidthPlateauResolvesToSegmentStartTime) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);
    const float attackPeakX = geometry.nodePosition(kAttackPeak).x;
    const float holdEndX = geometry.nodePosition(kHoldEnd).x;
    const float midPlateauX = (attackPeakX + holdEndX) * 0.5f;
    EXPECT_NEAR(geometry.timeForX(midPlateauX), model.getNode(kAttackPeak).x, 1e-9);
}

// ---------------------------------------------------------------------------
// Bend handle: absent on flat/non-bendable segments, tracks the curve midpoint otherwise
// ---------------------------------------------------------------------------

TEST(CurveEditorGeometryTest, NonBendableSegmentHasNoBendHandle) {
    const auto model = buildEnvelopeModel(); // hold segment is marked non-bendable
    const CurveEditorGeometry geometry(model, kBounds);
    EXPECT_FALSE(geometry.bendHandlePosition(kHoldSeg).has_value());
}

TEST(CurveEditorGeometryTest, FlatSegmentHasNoBendHandleEvenIfBendable) {
    CurveModel model(CurveMode::Fixed);
    std::vector<CurveNode> nodes(2);
    nodes[0] = CurveNode{0.0, 0.5f, false, false};
    nodes[1] = CurveNode{1.0, 0.5f, true, false}; // same level -> flat
    model.setNodes(nodes);
    ASSERT_TRUE(model.isBendable(0));

    const CurveEditorGeometry geometry(model, kBounds);
    EXPECT_FALSE(geometry.bendHandlePosition(0).has_value());
}

TEST(CurveEditorGeometryTest, BendHandleTracksCurveMidpointAsBendChanges) {
    auto model = buildEnvelopeModel();

    model.setBend(kDecaySeg, 0.0f);
    const CurveEditorGeometry linearGeometry(model, kBounds);
    const auto linearHandle = linearGeometry.bendHandlePosition(kDecaySeg);
    ASSERT_TRUE(linearHandle.has_value());
    EXPECT_FLOAT_EQ(linearHandle->y, linearGeometry.yForLevel(model.valueAt(kDecaySeg, 0.5f)));

    model.setBend(kDecaySeg, 0.8f);
    const CurveEditorGeometry bentGeometry(model, kBounds);
    const auto bentHandle = bentGeometry.bendHandlePosition(kDecaySeg);
    ASSERT_TRUE(bentHandle.has_value());
    EXPECT_FLOAT_EQ(bentHandle->y, bentGeometry.yForLevel(model.valueAt(kDecaySeg, 0.5f)));

    EXPECT_NE(linearHandle->y, bentHandle->y) << "changing bend should move the handle";
    // x is the pixel midpoint of the segment regardless of bend.
    EXPECT_FLOAT_EQ(linearHandle->x, bentHandle->x);
}

TEST(CurveEditorGeometryTest, BendHandleValueMatchesEnvelopeGeneratorShapeDirectly) {
    auto model = buildEnvelopeModel();
    model.setBend(kDecaySeg, -0.5f);
    const CurveEditorGeometry geometry(model, kBounds);

    const float start = model.getNode(kHoldEnd).y;
    const float end = model.getNode(kSustain).y;
    const float expectedLevel = start + (end - start) * synth::EnvelopeGenerator::shape(0.5f, -0.5f);

    const auto handle = geometry.bendHandlePosition(kDecaySeg);
    ASSERT_TRUE(handle.has_value());
    EXPECT_FLOAT_EQ(handle->y, geometry.yForLevel(expectedLevel));
}

// ---------------------------------------------------------------------------
// Hit-testing
// ---------------------------------------------------------------------------

TEST(CurveEditorGeometryTest, PinnedOriginIsNeverHit) {
    const auto model = buildEnvelopeModel();
    ASSERT_FALSE(model.getNode(kOrigin).xMovable);
    ASSERT_FALSE(model.getNode(kOrigin).yMovable);
    const CurveEditorGeometry geometry(model, kBounds);

    const auto result = geometry.hitTest(geometry.nodePosition(kOrigin));
    EXPECT_EQ(result.kind, CurveHitKind::None);
}

TEST(CurveEditorGeometryTest, PlateauSeparatedNodesAreEachSeparatelyGrabbable) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);

    const auto atAttackPeak = geometry.hitTest(geometry.nodePosition(kAttackPeak));
    EXPECT_EQ(atAttackPeak.kind, CurveHitKind::Node);
    EXPECT_EQ(atAttackPeak.index, kAttackPeak);

    const auto atHoldEnd = geometry.hitTest(geometry.nodePosition(kHoldEnd));
    EXPECT_EQ(atHoldEnd.kind, CurveHitKind::Node);
    EXPECT_EQ(atHoldEnd.index, kHoldEnd);
}

TEST(CurveEditorGeometryTest, NearestNodeWinsRegardlessOfEncounterOrder) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);

    // A point 9px right of attack-peak (index 1, checked FIRST) is only 3px left of hold-end
    // (index 2, checked SECOND and a HIGHER index) -- the nearer one must still win.
    const juce::Point<float> probe = geometry.nodePosition(kAttackPeak).translated(9.0f, 0.0f);
    const auto result = geometry.hitTest(probe);
    EXPECT_EQ(result.kind, CurveHitKind::Node);
    EXPECT_EQ(result.index, kHoldEnd);
}

TEST(CurveEditorGeometryTest, ExactPixelTieGoesToTheOnePaintedOnTop) {
    // Degenerate zero-width bounds collapses every node to the same x; giving every interior
    // node the same level collapses them to the same y too, forcing a genuine pixel tie.
    CurveModel model(CurveMode::Free);
    std::vector<CurveNode> nodes(4);
    nodes[0] = CurveNode{0.0, 0.0f, false, false}; // pinned, not hittable
    nodes[1] = CurveNode{0.3, 0.5f, true, true};
    nodes[2] = CurveNode{0.6, 0.5f, true, true};
    nodes[3] = CurveNode{1.0, 0.5f, true, true};
    model.setNodes(nodes);

    const juce::Rectangle<float> degenerateBounds{0.0f, 0.0f, 0.0f, kHeight};
    const CurveEditorGeometry geometry(model, degenerateBounds);

    ASSERT_FLOAT_EQ(geometry.nodePosition(1).x, geometry.nodePosition(2).x);
    ASSERT_FLOAT_EQ(geometry.nodePosition(1).y, geometry.nodePosition(3).y);

    const auto result = geometry.hitTest(geometry.nodePosition(1));
    EXPECT_EQ(result.kind, CurveHitKind::Node);
    EXPECT_EQ(result.index, 3) << "all three coincide: the last in index order is painted on top";
    EXPECT_EQ(geometry.hitTest(geometry.nodePosition(1), {3, 2, 1}).index, 1) << "a given order decides";
}

TEST(CurveEditorGeometryTest, NodeBeatsBendHandleEvenWhenHandleIsExactlyUnderThePoint) {
    // A segment short in BOTH duration and level span puts its bend-handle's pixel position
    // (the pixel midpoint between its two nodes, in both x and y) within hit radius of both
    // surrounding nodes -- the node priority rule must still win.
    CurveModel model(CurveMode::Fixed);
    std::vector<CurveNode> nodes(3);
    nodes[0] = CurveNode{0.0, 0.50f, true, true};
    nodes[1] = CurveNode{0.02, 0.51f, true, true};
    nodes[2] = CurveNode{1.0, 0.50f, true, true};
    model.setNodes(nodes);

    const CurveEditorGeometry geometry(model, kBounds);
    const auto handle = geometry.bendHandlePosition(0);
    ASSERT_TRUE(handle.has_value());
    ASSERT_LT(handle->getDistanceFrom(geometry.nodePosition(0)), CurveEditorGeometry::kHitRadiusPx);
    ASSERT_LT(handle->getDistanceFrom(geometry.nodePosition(1)), CurveEditorGeometry::kHitRadiusPx);

    const auto result = geometry.hitTest(*handle);
    EXPECT_EQ(result.kind, CurveHitKind::Node);
}

// ---------------------------------------------------------------------------
// Playhead mapping
// ---------------------------------------------------------------------------

TEST(CurveEditorGeometryTest, PlayheadAtProgressHalfMatchesTheBendHandlePosition) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);

    const auto handle = geometry.bendHandlePosition(kDecaySeg);
    ASSERT_TRUE(handle.has_value());
    const auto playheadPos = geometry.playheadPosition(CurvePlayhead{kDecaySeg, 0.5f});
    EXPECT_FLOAT_EQ(playheadPos.x, handle->x);
    EXPECT_FLOAT_EQ(playheadPos.y, handle->y);
}

TEST(CurveEditorGeometryTest, PlayheadAtProgressZeroAndOneMatchNodePositions) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);

    const auto start = geometry.playheadPosition(CurvePlayhead{kDecaySeg, 0.0f});
    EXPECT_FLOAT_EQ(start.x, geometry.nodePosition(kHoldEnd).x);
    EXPECT_FLOAT_EQ(start.y, geometry.nodePosition(kHoldEnd).y);

    const auto end = geometry.playheadPosition(CurvePlayhead{kDecaySeg, 1.0f});
    EXPECT_FLOAT_EQ(end.x, geometry.nodePosition(kSustain).x);
    EXPECT_FLOAT_EQ(end.y, geometry.nodePosition(kSustain).y);
}

// ---------------------------------------------------------------------------
// Grid ticks / label formatting
// ---------------------------------------------------------------------------

TEST(CurveEditorGeometryTest, GridTicksStartAtZeroAndStayWithinVisibleRange) {
    const auto model = buildEnvelopeModel();
    const CurveEditorGeometry geometry(model, kBounds);
    const auto ticks = geometry.computeGridTicks();
    ASSERT_FALSE(ticks.empty());
    EXPECT_DOUBLE_EQ(ticks.front(), 0.0);
    for (double t : ticks)
        EXPECT_LE(t, geometry.getVisibleRange() + 1e-6);
}

TEST(CurveEditorGeometryTest, DefaultTimeLabelFormatting) {
    EXPECT_EQ(CurveEditorGeometry::defaultTimeLabel(0.0), "0");
    EXPECT_EQ(CurveEditorGeometry::defaultTimeLabel(0.25), "250ms");
    EXPECT_EQ(CurveEditorGeometry::defaultTimeLabel(1.0), "1s");
    EXPECT_EQ(CurveEditorGeometry::defaultTimeLabel(1.5), "1.5s");
}
