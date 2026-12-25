// DrumFocusStepInTests.cpp -- the focused hit's step in from the keyboard ring, frame by frame: the hit under the ring
// eases in while the one it left eases out, on the cells and on a velocity lane's bars, and both land at once under
// Reduce Motion or Animations Off.
#include "DrumMachineGrooveFixture.h"
#include "UI/Layout/FocusVisible.h"
#include <gtest/gtest.h>

using namespace drumtest;
namespace drumgrid = synth::ui::drumgrid;

namespace {

constexpr int kKickPitch = 36;

struct ShownRings {
    ShownRings() { synth::ui::setFocusRingsShownForTest(true); }
    ~ShownRings() { synth::ui::setFocusRingsShownForTest(false); }
};

struct DrumFocusStepInTest : ::testing::Test {
    juce::ScopedJuceInitialiser_GUI juceInit;
    ShownRings rings;

    static void paint(juce::Component& c) { c.createComponentSnapshot(c.getLocalBounds()); }
};

} // namespace

TEST_F(DrumFocusStepInTest, AHitEasesInAsTheRingArrivesAndOutAsItLeaves) {
    AnimationModeGuard full(synth::ui::AnimationMode::full);
    GrooveFixture f;
    f.addHits(kKickPitch, {0, 1});
    auto& step = f.grid.focusStepInForTest();
    step.forceAnimateForTest(true);
    const auto first = drumgrid::cellKey(kKickPitch, 0);
    const auto second = drumgrid::cellKey(kKickPitch, 1);
    const int row = f.grid.rowOfPitch(kKickPitch);
    ASSERT_GE(row, 0);

    f.grid.setFocusCell({row, 0});
    paint(f.grid);
    EXPECT_FLOAT_EQ(step.amount(first), 0.0f) << "the ring arrives first";
    step.stepForTest(30.0);
    const float midway = step.amount(first);
    EXPECT_GT(midway, 0.0f);
    EXPECT_LT(midway, 1.0f);
    step.stepForTest(80.0);
    EXPECT_FLOAT_EQ(step.amount(first), 1.0f) << "landed within 0.08 s";

    f.grid.setFocusCell({row, 1});
    paint(f.grid);
    EXPECT_FLOAT_EQ(step.amount(first), 1.0f) << "the hit left behind starts from where it stood";
    step.stepForTest(30.0);
    EXPECT_GT(step.amount(first), 0.0f);
    EXPECT_LT(step.amount(first), 1.0f);
    EXPECT_GT(step.amount(second), 0.0f);
    EXPECT_LT(step.amount(second), 1.0f);
    step.stepForTest(80.0);
    EXPECT_FLOAT_EQ(step.amount(first), 0.0f);
    EXPECT_FLOAT_EQ(step.amount(second), 1.0f);
}

TEST_F(DrumFocusStepInTest, TheStepInLandsAtOnceUnderReduceMotionAndAnimationsOff) {
    for (const auto mode : {synth::ui::AnimationMode::reduced, synth::ui::AnimationMode::off}) {
        AnimationModeGuard guard(mode);
        GrooveFixture f;
        f.addHits(kKickPitch, {0});
        f.grid.focusStepInForTest().forceAnimateForTest(true);
        f.grid.setFocusCell({f.grid.rowOfPitch(kKickPitch), 0});
        paint(f.grid);
        EXPECT_FLOAT_EQ(f.grid.focusStepInForTest().amount(drumgrid::cellKey(kKickPitch, 0)), 1.0f)
            << static_cast<int>(mode);
    }
}

TEST_F(DrumFocusStepInTest, ALaneBarEasesInWithTheRing) {
    AnimationModeGuard full(synth::ui::AnimationMode::full);
    synth::ui::DrumHitLane lane(DrumLaneKind::Loudness);
    lane.setSize(400, 80);
    synth::ui::DrumHitLane::Mapping mapping;
    mapping.stepRange = [](int step) { return juce::Range<int>(40 + step * 24, 40 + (step + 1) * 24); };
    mapping.stepAt = [](int x) { return x < 40 ? -1 : (x - 40) / 24; };
    mapping.gutterWidth = 40;
    lane.setMapping(mapping);
    lane.setHits({{0, 100}, {1, 100}}, "Kick", juce::Colours::orange);
    auto& step = lane.focusStepInForTest();
    step.forceAnimateForTest(true);

    lane.setFocusedHit(0);
    paint(lane);
    step.stepForTest(30.0);
    EXPECT_GT(step.amount(0), 0.0f);
    EXPECT_LT(step.amount(0), 1.0f);

    lane.setFocusedHit(1);
    paint(lane);
    step.stepForTest(80.0);
    EXPECT_FLOAT_EQ(step.amount(0), 0.0f);
    EXPECT_FLOAT_EQ(step.amount(1), 1.0f);
}
