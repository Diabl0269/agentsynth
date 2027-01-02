// PointCrowdingTests.cpp -- crowded dots shrink and never hide (bug kinds sibling-gap and motion-over-time): the shared
// radius function, the glide of a size that jumps, and both editors that used to leave dots out, at the densest.
#include "../../ModuleViews/CurveEditor/CurveEditorTestHelpers.h"
#include "../../Timeline/AutomationLanes/AutomationLanesTestFixture.h"
#include "UI/Layout/PointEditing/PointCrowding.h"
#include "UI/Layout/PointEditing/PointDotSizes.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include <gtest/gtest.h>

using namespace synth::ui;
namespace crowding = synth::ui::point_crowding;

namespace {

constexpr float kFull = 5.0f;

float radiusInRun(float gap) {
    crowding::Spacing spacing;
    spacing.take(gap);
    spacing.take(gap);
    return crowding::radiusFor(spacing, kFull);
}

// A triangle wave of `points` nodes: every dot has close neighbours on both sides.
CurveModel denseModel(int points) {
    std::vector<CurveNode> nodes;
    for (int i = 0; i < points; ++i) {
        const bool end = i == 0 || i == points - 1;
        nodes.push_back({(double)i / (points - 1), i % 2 == 0 ? 0.45f : 0.55f, !end, !end});
    }
    CurveModel model(CurveMode::Free);
    model.setNodes(nodes);
    return model;
}

struct CurveRig {
    CurveRig(int points, int width) {
        curve.setBounds(0, 0, width, 160);
        curve.setModel(denseModel(points));
    }
    CurveEditorComponent curve;
};

} // namespace

TEST(PointCrowding, TheRadiusEasesDownWithTheGapWithoutAJumpAndNeverReachesZero) {
    EXPECT_FLOAT_EQ(radiusInRun(40.0f), kFull);
    EXPECT_FLOAT_EQ(radiusInRun(crowding::kRoomyPx), kFull);
    EXPECT_NEAR(radiusInRun(crowding::kTightPx), crowding::kSmallRadius, 1.0e-4f);
    EXPECT_FLOAT_EQ(radiusInRun(0.0f), crowding::kLineRadius) << "a run with no room is as wide as its line";
    float last = radiusInRun(0.0f);
    for (float gap = 0.0f; gap < 10.0f; gap += 0.05f) {
        const float radius = radiusInRun(gap);
        EXPECT_GE(radius, last) << gap;
        EXPECT_LT(radius - last, 0.08f) << "a step at " << gap << " px";
        EXPECT_GE(radius, crowding::kLineRadius) << gap;
        last = radius;
    }
}

TEST(PointCrowding, AStackedPairKeepsItsTwoDotsAndADistantNeighbourInTimeOnlyDoesNotShrinkThem) {
    const auto pair = crowding::spacings({{10.0f, 10.0f}, {60.0f, 10.0f}, {61.0f, 10.0f}, {120.0f, 10.0f}});
    EXPECT_FLOAT_EQ(crowding::radiusFor(pair[0], kFull), kFull);
    EXPECT_FLOAT_EQ(crowding::radiusFor(pair[1], kFull), crowding::kSmallRadius);
    const auto step = crowding::spacings({{50.0f, 10.0f}, {50.0f, 90.0f}});
    EXPECT_FLOAT_EQ(crowding::radiusFor(step[0], kFull), kFull) << "the two dots of an upright step are far apart";
}

TEST(PointCrowding, ASizeThatJumpsGlidesAndADotThatCameOrWentShiftsNoOther) {
    juce::Component owner;
    PointDotSizes sizes(owner);
    sizes.tweenForTest().forceAnimateForTest(true);
    sizes.follow({{0, {0.0, 0.5}, 5.0f}, {1, {0.5, 0.5}, 5.0f}, {2, {1.0, 0.5}, 5.0f}});
    // A dot came in beside the last one, which is now number 3.
    sizes.changed({{0, {0.0, 0.5}, 5.0f}, {1, {0.5, 0.5}, 5.0f}, {2, {0.99, 0.5}, 2.5f}, {3, {1.0, 0.5}, 2.5f}});
    EXPECT_FLOAT_EQ(sizes.drawn(3, 2.5f), 5.0f) << "it starts at the size it had";
    EXPECT_FLOAT_EQ(sizes.drawn(0, 5.0f), 5.0f);
    sizes.tweenForTest().stepForTest(60.0);
    const float midway = sizes.drawn(3, 2.5f);
    EXPECT_GT(midway, 2.5f);
    EXPECT_LT(midway, 5.0f);
    sizes.tweenForTest().stepForTest(400.0);
    EXPECT_FLOAT_EQ(sizes.drawn(3, 2.5f), 2.5f);
}

TEST(PointCrowding, EveryDotOfADenseCurveIsDrawnAndCanBePicked) {
    using synth::ui::test::curveLeftClick;
    CurveRig rig(300, 400);
    const auto radii = rig.curve.getDrawnDotRadiiForTest();
    ASSERT_EQ(radii.size(), 300u);
    for (const float radius : radii) {
        EXPECT_GE(radius, crowding::kLineRadius);
        EXPECT_LE(radius, crowding::kSmallRadius);
    }
    for (int i = 1; i < 299; i += 7) {
        const auto at = rig.curve.getGeometryForTest().nodePosition(i);
        rig.curve.mouseDown(curveLeftClick(rig.curve, at));
        rig.curve.mouseUp(curveLeftClick(rig.curve, at));
        EXPECT_EQ(rig.curve.getSelectedIndex(), i);
        EXPECT_GE(rig.curve.getDrawnDotRadiiForTest()[(size_t)i], CurveEditorGeometry::kNodeRadiusPx)
            << "the picked dot is full size";
    }
}

TEST(PointCrowding, APickedCrowdShrinksLikeAnyRunAndOnePickedDotOfItStaysFullSize) {
    CurveRig rig(240, 400);
    const float plain = rig.curve.getDrawnDotRadiiForTest()[100];
    ASSERT_LT(plain, crowding::kSmallRadius + 0.5f);
    ASSERT_TRUE(rig.curve.selectAllMovable());
    ASSERT_GT(rig.curve.getSelectedIndices().size(), 200u);
    EXPECT_LT(rig.curve.getDrawnDotRadiiForTest()[100], crowding::kSmallRadius + 0.5f) << "no thick band";
    CurveRig alone(240, 400);
    while (alone.curve.getSelectedIndex() != 100)
        ASSERT_GE(alone.curve.selectNodeRelative(1), 0);
    EXPECT_GE(alone.curve.getDrawnDotRadiiForTest()[100], CurveEditorGeometry::kNodeRadiusPx);
    EXPECT_NEAR(alone.curve.getDrawnDotRadiiForTest()[60], plain, 0.5f);
}

TEST(PointCrowding, BendHandlesThatComeNearEachOtherFadeEvenOnLongSegmentsAndComeBackWithTheZoom) {
    // A tall zigzag: every segment is 100 px long or so, yet its handle is a few pixels from the next one.
    std::vector<CurveNode> nodes;
    for (int i = 0; i <= 80; ++i)
        nodes.push_back({i / 80.0, i % 2 == 0 ? 0.1f : 0.9f, i > 0 && i < 80, i > 0 && i < 80});
    CurveModel model(CurveMode::Free);
    model.setNodes(nodes);
    CurveEditorComponent curve;
    curve.setBounds(0, 0, 400, 160);
    curve.setModel(model);
    for (const auto& handle : curve.getDrawnBendHandlesForTest())
        EXPECT_LT(handle.alpha, 0.01f) << handle.segment;
    curve.setZoomEnabled(true);
    curve.getZoomView()->setView(PointViewZoom{}.zoomedAround(0.5, 8.0));
    for (const auto& handle : curve.getDrawnBendHandlesForTest())
        EXPECT_FLOAT_EQ(handle.alpha, 1.0f) << handle.segment;
}

TEST(PointCrowding, ACrowdedBendHandleFadesInUnderThePointerAndOutAfterItAndAtOnceWithReducedMotion) {
    for (const bool reduced : {false, true}) {
        setReducedMotionForTest(reduced);
        CurveEditorComponent curve;
        curve.setBounds(0, 0, 400, 160);
        CurveModel model(CurveMode::Free);
        std::vector<CurveNode> nodes;
        for (int i = 0; i <= 80; ++i)
            nodes.push_back({i / 80.0, i % 2 == 0 ? 0.1f : 0.9f, i > 0 && i < 80, i > 0 && i < 80});
        model.setNodes(nodes);
        curve.setModel(model);
        auto& tween = curve.getHandleTweenForTest();
        tween.forceAnimateForTest(!reduced);
        const auto alpha = [&curve] {
            float shown = 0.0f;
            for (const auto& handle : curve.getDrawnBendHandlesForTest())
                shown = std::max(shown, handle.alpha);
            return shown;
        };
        const auto at = curve.getGeometryForTest().bendHandlePosition(40);
        ASSERT_TRUE(at.has_value());
        ASSERT_LT(alpha(), 0.01f);
        curve.mouseMove(synth::ui::test::curveLeftClick(curve, *at));
        if (!reduced) {
            EXPECT_LT(alpha(), 0.05f) << "it starts unseen";
            tween.stepForTest(60.0);
            EXPECT_GT(alpha(), 0.1f);
            EXPECT_LT(alpha(), 0.95f);
        }
        tween.stepForTest(400.0);
        EXPECT_FLOAT_EQ(alpha(), 1.0f);
        curve.mouseExit(synth::ui::test::curveLeftClick(curve, *at));
        if (!reduced) {
            EXPECT_GT(alpha(), 0.95f) << "it starts as it was drawn";
            tween.stepForTest(60.0);
            EXPECT_GT(alpha(), 0.05f);
            EXPECT_LT(alpha(), 0.9f);
            tween.stepForTest(400.0);
        }
        EXPECT_LT(alpha(), 0.01f);
        setReducedMotionForTest(std::nullopt);
    }
}

TEST(PointCrowding, ZoomingADenseCurveGrowsItsDotsBackSmoothly) {
    CurveRig rig(200, 400);
    rig.curve.setZoomEnabled(true);
    auto& zoom = *rig.curve.getZoomView();
    float last = rig.curve.getDrawnDotRadiiForTest()[100];
    for (double factor = 1.02; factor < 30.0; factor *= 1.02) {
        zoom.setView(PointViewZoom{}.zoomedAround(0.5, factor));
        const float radius = rig.curve.getDrawnDotRadiiForTest()[100];
        EXPECT_GE(radius, last - 1.0e-3f) << factor;
        EXPECT_LT(radius - last, 0.35f) << "the size jumped at " << factor << "x";
        last = radius;
    }
    EXPECT_FLOAT_EQ(last, CurveEditorGeometry::kNodeRadiusPx);
}

TEST(PointCrowding, AnotherDenserCurveGlidesTheDotsToTheirNewSizeAndLandsAtOnceWithReducedMotion) {
    for (const bool reduced : {false, true}) {
        setReducedMotionForTest(reduced);
        CurveRig rig(61, 800);
        auto& tween = rig.curve.getDotSizesForTest().tweenForTest();
        tween.forceAnimateForTest(!reduced);
        const float before = rig.curve.getDrawnDotRadiiForTest()[30];
        EXPECT_FLOAT_EQ(before, CurveEditorGeometry::kNodeRadiusPx);
        rig.curve.createComponentSnapshot(rig.curve.getLocalBounds()); // on screen before the change
        // The same curve with a dot 3 px beside one of its own.
        auto model = rig.curve.getModel();
        auto nodes = std::vector<CurveNode>();
        for (int i = 0; i < model.getNumNodes(); ++i) {
            nodes.push_back(model.getNode(i));
            if (i == 30)
                nodes.push_back({model.getNode(i).x + 3.0 / 800.0, model.getNode(i).y, true, true});
        }
        model.setNodes(nodes);
        rig.curve.setModel(model, true); // as an undo or a stamp from outside lands
        const float resting = crowding::kSmallRadius;
        if (reduced) {
            EXPECT_NEAR(rig.curve.getDrawnDotRadiiForTest()[30], resting, 0.2f) << "at once";
        } else {
            EXPECT_NEAR(rig.curve.getDrawnDotRadiiForTest()[30], before, 0.01f) << "it starts where it was drawn";
            tween.stepForTest(60.0);
            const float midway = rig.curve.getDrawnDotRadiiForTest()[30];
            EXPECT_GT(midway, resting + 0.2f);
            EXPECT_LT(midway, before - 0.2f);
            tween.stepForTest(400.0);
            EXPECT_NEAR(rig.curve.getDrawnDotRadiiForTest()[30], resting, 0.2f);
        }
        setReducedMotionForTest(std::nullopt);
    }
}
