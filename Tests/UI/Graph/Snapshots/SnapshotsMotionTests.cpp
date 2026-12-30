// How the snapshots panel moves: it grows out of the button and shrinks back into it, and the ring and its knobs travel
// rather than jump. Frames are stepped by hand, since no VBlank reaches an off-screen canvas.
#include "SnapshotsCardRig.h"
#include "UI/Graph/CableRetractAnimator/CableRetractAnimator.h"
#include "UI/Graph/Snapshots/SnapshotPanels.h"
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

    /** `area` of the map as drawn now. */
    static juce::Image look(MorphMap& map, juce::Rectangle<int> area) { return map.createComponentSnapshot(area); }
    /** How much two pictures of one place differ, summed over their pixels. */
    static double difference(const juce::Image& a, const juce::Image& b) {
        double sum = 0.0;
        for (int y = 0; y < a.getHeight(); ++y)
            for (int x = 0; x < a.getWidth(); ++x)
                sum +=
                    std::abs(a.getPixelAt(x, y).getPerceivedBrightness() - b.getPixelAt(x, y).getPerceivedBrightness());
        return sum;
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
    const auto button =
        canvas.getLocalArea(&rig.feature().button(), rig.feature().button().getLocalBounds()).getCentre();
    rig.editor->deleteModule(&rig.card());
    rig.editor->updateComponents();
    synth::ui::LeavingSnapshotsPanel* picture = nullptr;
    for (auto* child : canvas.getChildren())
        EXPECT_EQ(dynamic_cast<synth::ui::SnapshotsPanel*>(child), nullptr) << "the live panel outlived its module";
    for (auto* child : canvas.getChildren())
        if (auto* leaving = dynamic_cast<synth::ui::LeavingSnapshotsPanel*>(child);
            leaving != nullptr && leaving->getBounds() == bounds)
            picture = leaving;
    ASSERT_NE(picture, nullptr) << "the panel vanished in one frame";
    // It shrinks straight into the button: it never leaves the space between where it stood and the button.
    const auto room = bounds.getUnion(juce::Rectangle<int>(1, 1).withCentre(button)).expanded(1);
    int width = bounds.getWidth();
    for (const float t : {0.25f, 0.5f, 0.75f, 1.0f}) {
        picture->setProgress(t);
        const auto drawn = canvas.getLocalArea(picture, picture->getLocalBounds());
        EXPECT_TRUE(room.contains(drawn)) << "it strayed at " << t << ": " << drawn.toString();
        EXPECT_LT(drawn.getWidth(), width) << "at " << t;
        width = drawn.getWidth();
    }
    EXPECT_LT(width, bounds.getWidth() / 10);
    EXPECT_LT(picture->getAlpha(), 0.05f);
}

TEST_F(SnapshotsMotion, TurningDepthOffFadesTheBarsCaptionOut) {
    CardRig rig;
    rig.feature().open(false, false);
    auto& map = rig.panel().map();
    rig.param("snap3D").setValueNotifyingHost(1.0f);
    rig.tick();
    map.stepDepthMotionForTest(0.0);
    map.stepDepthMotionForTest(kLongMs);
    ASSERT_TRUE(map.getBarsCaption().isNotEmpty());
    const juce::Rectangle<int> caption(map.getWidth() - 100, 2, 98, 12);
    const auto shown = look(map, caption);
    rig.param("snap3D").setValueNotifyingHost(0.0f);
    rig.tick();
    map.stepDepthMotionForTest(0.0);
    const auto first = look(map, caption);
    map.stepDepthMotionForTest(kLongMs);
    const auto gone = look(map, caption);
    ASSERT_GT(difference(shown, gone), 1.0);
    EXPECT_LT(difference(shown, first), 0.2 * difference(shown, gone)) << "the words went in one frame";
}

TEST_F(SnapshotsMotion, ADeletedDotTakesItsNameWithIt) {
    CardRig rig;
    rig.feature().open(false, false);
    auto& map = rig.panel().map();
    const auto dot = map.getDotStop(0)->getBounds().getCentre();
    ASSERT_LT((float)dot.x, (float)map.getWidth() * 0.65f) << "its name is on the right";
    const juce::Rectangle<int> name(dot.x + 12, dot.y - 21, 40, 13);
    const auto shown = look(map, name);
    map.onDeleteDot(0);
    rig.tick();
    map.stepMotionForTest(0.0);
    const auto first = look(map, name);
    map.stepMotionForTest(kLongMs);
    const auto gone = look(map, name);
    ASSERT_GT(difference(shown, gone), 1.0);
    EXPECT_LT(difference(shown, first), 0.2 * difference(shown, gone)) << "the name went before its dot";
}

TEST_F(SnapshotsMotion, TheLineBesideAddFadesInWithTheFirstSnapshot) {
    CardRig rig(/*bare=*/true);
    rig.feature().open(false, false);
    auto& panel = rig.panel();
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_TRUE(panel.statusText().isEmpty());
    ASSERT_GE(panel.addSnapshot(), 0);
    rig.tick();
    ASSERT_TRUE(panel.statusText().isNotEmpty());
    const juce::Label* line = nullptr;
    for (auto* child : panel.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child); label != nullptr && label->getText() == panel.statusText())
            line = label;
    ASSERT_NE(line, nullptr);
    EXPECT_LT(line->getAlpha(), 0.2f) << "it was there in one frame";
    FadeVisibility::stepAllForTest(1.0f);
    EXPECT_FLOAT_EQ(line->getAlpha(), 1.0f);
}

TEST_F(SnapshotsMotion, TheDotOnTheButtonRidesACableThatGoesOrComesBack) {
    CardRig rig(false, /*withLfo=*/true);
    const auto cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    ASSERT_TRUE(cable->parkedEnd);
    const auto inkAtButton = [&](const CableRetractAnimator& motion, bool leaving) {
        // A software image: Windows' default Direct2D image is not drawn into until its Graphics goes away.
        juce::Image image(juce::Image::ARGB, rig.canvas().getWidth(), rig.canvas().getHeight(), true,
                          juce::SoftwareImageType());
        juce::Graphics g(image);
        if (leaving)
            rig.panels().paintLeavingButtonDots(g, motion);
        else
            EXPECT_TRUE(rig.panels().paintButtonDot(g, *cable, motion));
        return image.getPixelAt(juce::roundToInt(cable->p2.x), juce::roundToInt(cable->p2.y)).getAlpha();
    };
    CableRetractAnimator motion;
    ASSERT_TRUE(motion.arm({*cable}, {}));
    motion.applyTweenAt(0.0f);
    EXPECT_GT(inkAtButton(motion, true), 200) << "the dot went before its cable";
    motion.applyTweenAt(0.9f);
    EXPECT_EQ(inkAtButton(motion, true), 0) << "it rides the wire's end";
    CableRetractAnimator::Options undo;
    undo.growAdded = true;
    ASSERT_TRUE(motion.arm({}, {*cable}, undo));
    motion.applyTweenAt(0.0f);
    EXPECT_EQ(inkAtButton(motion, false), 0) << "the dot came before its cable";
    motion.finish();
    EXPECT_GT(inkAtButton(motion, false), 200);
}

// Redoing a delete pulls the module's cables back, with the card they ended on already gone.
TEST_F(SnapshotsMotion, TheDotOnTheButtonLeavesWithItsCableWhenTheModuleGoesToo) {
    CardRig rig(false, /*withLfo=*/true);
    const auto cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    auto& canvas = rig.canvas();
    rig.editor->setSelectedNodes({rig.node(kDelayUuid)->nodeID});
    rig.editor->deleteSelection();
    ASSERT_EQ(rig.cardOf(kDelayUuid), nullptr);
    ASSERT_TRUE(rig.undo.undo());
    ASSERT_NE(rig.cardOf(kDelayUuid), nullptr);
    ASSERT_TRUE(rig.undo.redo());
    ASSERT_EQ(rig.cardOf(kDelayUuid), nullptr);

    auto& motion = rig.editor->getCableRetractForTest();
    motion.applyTweenAt(0.0f);
    juce::Image image(juce::Image::ARGB, canvas.getWidth(), canvas.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    rig.panels().paintLeavingButtonDots(g, motion);
    EXPECT_GT(image.getPixelAt(juce::roundToInt(cable->p2.x), juce::roundToInt(cable->p2.y)).getAlpha(), 200)
        << "the dot went before its cable";
}
