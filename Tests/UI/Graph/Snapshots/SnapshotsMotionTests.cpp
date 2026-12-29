// How the snapshots panel moves: it grows out of the button and shrinks back into it, and the ring and its knobs travel
// rather than jump. Frames are stepped by hand, since no VBlank reaches an off-screen canvas.
#include "SnapshotsCardRig.h"
#include "UI/Layout/ControlMotion.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/KeyGlide/SliderGlideCalls.h"
#include "UI/Layout/KeyGlide/SliderValueGlide.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include <cmath>

using namespace snapshot_test;
using synth::ui::AnimationMode;
using synth::ui::FadeVisibility;
using synth::ui::MorphMap;
using synth::ui::SliderValueGlide;

namespace {

constexpr double kFrameMs = 16.0;
constexpr double kLongMs = 1000.0;

class SnapshotsMotion : public ::testing::Test {
protected:
    void SetUp() override {
        previous_ = synth::ui::animationMode();
        synth::ui::setAnimationMode(AnimationMode::full);
        animate(true);
    }
    void TearDown() override {
        animate(false);
        synth::ui::setAnimationMode(previous_);
    }
    static void animate(bool on) {
        FadeVisibility::setAnimateOffScreenForTest(on);
        MorphMap::setAnimateOffScreenForTest(on);
        SliderValueGlide::forceAllForTest(on);
    }

    static float scaleOf(CardRig& rig) { return rig.panel().getTransform().mat00; }
    static juce::Point<float> buttonOnCanvas(CardRig& rig) {
        auto& button = rig.feature().button();
        return rig.card().getPosition().toFloat() + button.getBounds().toFloat().getCentre();
    }

private:
    AnimationMode previous_ = AnimationMode::followSystem;
};

} // namespace

TEST_F(SnapshotsMotion, ThePanelGrowsOutOfTheButtonAndShrinksBackIntoIt) {
    using namespace synth::ui::popup_motion;
    CardRig rig;
    rig.feature().open(true, false);
    const auto pivot = buttonOnCanvas(rig);
    EXPECT_FLOAT_EQ(scaleOf(rig), kGrowInStartScale) << "the first frame is already the small one";
    EXPECT_FLOAT_EQ(rig.panel().getAlpha(), 0.0f);
    float scale = scaleOf(rig), alpha = 0.0f;
    for (double ms = 0.0; ms <= kGrowInMs; ms += kFrameMs) {
        rig.feature().stepMotionForTest(ms);
        const auto at = pivot.transformedBy(rig.panel().getTransform());
        EXPECT_NEAR(at.getDistanceFrom(pivot), 0.0f, 0.05f) << "it grows about the button's centre, at " << ms;
        EXPECT_LT(std::abs(scaleOf(rig) - scale), 0.25f) << "a jump at " << ms;
        EXPECT_GE(rig.panel().getAlpha(), alpha) << ms;
        scale = scaleOf(rig);
        alpha = rig.panel().getAlpha();
    }
    rig.feature().stepMotionForTest(kLongMs);
    EXPECT_TRUE(rig.panel().getTransform().isIdentity());
    EXPECT_FLOAT_EQ(rig.panel().getAlpha(), 1.0f);

    rig.feature().close();
    EXPECT_TRUE(rig.panel().isVisible()) << "it shrinks before it goes";
    EXPECT_NEAR(scaleOf(rig), 1.0f, 0.01f);
    rig.feature().stepMotionForTest(0.0);
    rig.feature().stepMotionForTest(kGrowOutMs * 0.9);
    EXPECT_LT(scaleOf(rig), 0.5f);
    EXPECT_LT(rig.panel().getAlpha(), 0.5f);
    EXPECT_NEAR(pivot.transformedBy(rig.panel().getTransform()).getDistanceFrom(pivot), 0.0f, 0.05f);
    rig.feature().stepMotionForTest(kLongMs);
    EXPECT_FALSE(rig.panel().isVisible());
}

TEST_F(SnapshotsMotion, APanelTurnedRoundOnItsWayGoesOnFromWhereItIs) {
    CardRig rig;
    rig.feature().open(true, false);
    rig.feature().stepMotionForTest(0.0);
    rig.feature().stepMotionForTest(50.0);
    const float scale = scaleOf(rig), alpha = rig.panel().getAlpha();
    ASSERT_GT(scale, 0.45f);
    ASSERT_LT(alpha, 0.95f);
    rig.feature().close();
    EXPECT_NEAR(scaleOf(rig), scale, 0.001f);
    EXPECT_NEAR(rig.panel().getAlpha(), alpha, 0.01f);
    rig.feature().stepMotionForTest(0.0);
    rig.feature().stepMotionForTest(60.0);
    const float leavingScale = scaleOf(rig), leavingAlpha = rig.panel().getAlpha();
    EXPECT_LT(leavingAlpha, alpha);
    rig.feature().open(true, false);
    EXPECT_NEAR(scaleOf(rig), leavingScale, 0.001f);
    EXPECT_NEAR(rig.panel().getAlpha(), leavingAlpha, 0.01f);
    rig.feature().stepMotionForTest(0.0);
    rig.feature().stepMotionForTest(kLongMs);
    EXPECT_TRUE(rig.panel().isVisible());
    EXPECT_FLOAT_EQ(rig.panel().getAlpha(), 1.0f);
    EXPECT_TRUE(rig.panel().getTransform().isIdentity());
}

TEST_F(SnapshotsMotion, UnderReduceMotionThePanelOnlyFades) {
    synth::ui::setAnimationMode(AnimationMode::reduced);
    CardRig rig;
    rig.feature().open(true, false);
    EXPECT_FLOAT_EQ(rig.panel().getAlpha(), 0.0f);
    bool sawBetween = false;
    for (double ms = 0.0; ms <= 80.0; ms += 10.0) {
        rig.feature().stepMotionForTest(ms);
        EXPECT_FLOAT_EQ(scaleOf(rig), 1.0f) << ms;
        sawBetween |= rig.panel().getAlpha() > 0.1f && rig.panel().getAlpha() < 0.9f;
    }
    EXPECT_TRUE(sawBetween);
    rig.feature().stepMotionForTest(kLongMs);
    rig.feature().close();
    rig.feature().stepMotionForTest(0.0);
    rig.feature().stepMotionForTest(40.0);
    EXPECT_FLOAT_EQ(scaleOf(rig), 1.0f);
    EXPECT_GT(rig.panel().getAlpha(), 0.1f);
    EXPECT_LT(rig.panel().getAlpha(), 0.9f);
    rig.feature().stepMotionForTest(kLongMs);
    EXPECT_FALSE(rig.panel().isVisible());
}

TEST_F(SnapshotsMotion, WithAnimationsOffThePanelIsThereAndGoneAtOnce) {
    synth::ui::setAnimationMode(AnimationMode::off);
    CardRig rig;
    rig.feature().open(true, false);
    EXPECT_FLOAT_EQ(rig.panel().getAlpha(), 1.0f);
    EXPECT_TRUE(rig.panel().getTransform().isIdentity());
    rig.feature().close();
    EXPECT_FALSE(rig.panel().isVisible());
}

// The ring slid to a new dot while Snap X and Snap Y snapped to it.
TEST_F(SnapshotsMotion, ANewDotUnderABlendTakesTheRingAndItsKnobsThereInOneGlide) {
    CardRig rig;
    rig.feature().open(false, false);
    auto& map = rig.panel().map();
    auto& knob = rig.panel().knob(0);
    const float from = map.getDrawnCursor().x;
    ASSERT_NEAR(from, 0.5f, 0.01f);
    ASSERT_GE(rig.panel().addSnapshot(juce::Point<float>(0.9f, 0.5f)), 0);
    EXPECT_NEAR(map.getDrawnCursor().x, from, 0.01f) << "the ring starts where it was";
    EXPECT_NEAR(synth::ui::drawnProportionOf(knob), from, 0.01) << "and so does its knob";
    EXPECT_NEAR(knob.getValue(), 0.9, 0.01) << "while the value is final";
    map.stepMoveGlideForTest(0.0);
    synth::ui::valueGlideOf(knob)->stepForTest(0.0);
    map.stepMoveGlideForTest(60.0);
    synth::ui::valueGlideOf(knob)->stepForTest(60.0);
    const double ring = map.getDrawnCursor().x, turned = synth::ui::drawnProportionOf(knob);
    EXPECT_GT(ring, 0.55);
    EXPECT_LT(ring, 0.89);
    EXPECT_NEAR(turned, ring, 0.05) << "the knob turns with the ring";
    map.stepMoveGlideForTest(kLongMs);
    synth::ui::valueGlideOf(knob)->stepForTest(kLongMs);
    EXPECT_NEAR(map.getDrawnCursor().x, 0.9f, 0.01f);
    EXPECT_NEAR(synth::ui::drawnProportionOf(knob), 0.9, 0.01);
}

TEST_F(SnapshotsMotion, AnUndoneRingMoveGlidesBack) {
    CardRig rig;
    rig.feature().open(false, false);
    auto& map = rig.panel().map();
    auto& knob = rig.panel().knob(0);
    rig.drag(map, map.getCursorCentre(), {45.0f, 0.0f});
    rig.tick();
    const float moved = map.getDrawnCursor().x;
    ASSERT_GT(moved, 0.6f);
    ASSERT_TRUE(rig.undo.undo());
    rig.tick();
    EXPECT_NEAR(map.getDrawnCursor().x, moved, 0.02f) << "the first frame after the undo is where the ring was";
    EXPECT_NEAR(synth::ui::drawnProportionOf(knob), moved, 0.02);
    map.stepMoveGlideForTest(0.0);
    map.stepMoveGlideForTest(kLongMs);
    EXPECT_NEAR(map.getDrawnCursor().x, 0.5f, 0.02f);
}

// The module is freed before its card goes, so the panel's picture is what shrinks away, not the panel.
TEST_F(SnapshotsMotion, ADeletedModulesPanelShrinksAwayAsAPicture) {
    CardRig rig;
    rig.feature().open(false, false);
    const auto bounds = rig.panel().getBounds();
    auto& canvas = rig.canvas();
    rig.editor->deleteModule(&rig.card());
    rig.editor->updateComponents();
    const synth::ui::control_motion::ShrinkGhost* picture = nullptr;
    for (auto* child : canvas.getChildren())
        EXPECT_EQ(dynamic_cast<synth::ui::SnapshotsPanel*>(child), nullptr) << "the live panel outlived its module";
    for (auto* child : canvas.getChildren())
        if (auto* ghost = dynamic_cast<synth::ui::control_motion::ShrinkGhost*>(child);
            ghost != nullptr && ghost->getBounds() == bounds)
            picture = ghost;
    EXPECT_NE(picture, nullptr) << "the panel vanished in one frame";
}
