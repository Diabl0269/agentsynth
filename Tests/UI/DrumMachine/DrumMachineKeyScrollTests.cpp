// The keyboard scrolls the drum grid as every view jump scrolls: Home, End and the arrows fly the view to the cell they
// focus, a press mid-flight lands where separate presses would, and Reduce Motion, Animations Off and any other move of
// the view end the flight.
// Also the focused hit's step in from the keyboard ring, frame by frame: the hit under the ring eases in while the one
// it left eases out, on the cells and on a velocity lane's bars, and both land at once under Reduce Motion or
// Animations Off.

#include "DrumMachineGrooveFixture.h"
#include "UI/Layout/FocusVisible.h"

using drumtest::AnimationModeGuard;
using drumtest::GrooveFixture;
namespace drumgrid = synth::ui::drumgrid;

namespace {

constexpr double kZoomedIn = 200.0; // px per beat: about four of the clip's eight beats show

struct KeyScrollFixture : GrooveFixture {
    explicit KeyScrollFixture(synth::ui::AnimationMode mode = synth::ui::AnimationMode::full)
        : animations(mode) {
        grid.setHorizontalView(kZoomedIn, 0.0);
        grid.setFocusCell({0, 0});
        wheel().setAnimateOffScreenForTest(true);
    }
    synth::ui::WheelScrollRouter& wheel() { return grid.getWheelForTest(); }
    double firstBeat() const { return grid.getViewState().firstVisibleBeat; }
    void press(int code) { grid.keyPressed(juce::KeyPress(code)); }
    void land() { wheel().stepForTest(1000.0); }
    double endBeat() const { return 8.0 - static_cast<double>(grid.gridRegion().getWidth()) / kZoomedIn; }

    AnimationModeGuard animations;
};

} // namespace

TEST(DrumMachineKeyScroll, EndAndHomeFlyTheViewInsteadOfJumping) {
    KeyScrollFixture f;
    f.press(juce::KeyPress::endKey);
    EXPECT_DOUBLE_EQ(f.firstBeat(), 0.0) << "the press itself moves nothing";
    f.wheel().stepForTest(60.0);
    EXPECT_GT(f.firstBeat(), 0.0);
    EXPECT_LT(f.firstBeat(), f.endBeat());
    f.land();
    EXPECT_NEAR(f.firstBeat(), f.endBeat(), 1.0e-6);
    EXPECT_FALSE(f.wheel().isActive());

    f.press(juce::KeyPress::homeKey);
    EXPECT_NEAR(f.firstBeat(), f.endBeat(), 1.0e-6);
    f.wheel().stepForTest(60.0);
    EXPECT_GT(f.firstBeat(), 0.0);
    f.land();
    EXPECT_NEAR(f.firstBeat(), 0.0, 1.0e-6);
}

TEST(DrumMachineKeyScroll, ArrowsPressedMidFlightLandWhereSeparatePressesDo) {
    KeyScrollFixture held;
    KeyScrollFixture separate;
    for (int i = 0; i < 22; ++i) {
        held.press(juce::KeyPress::rightKey);
        separate.press(juce::KeyPress::rightKey);
        separate.land();
    }
    held.land();
    EXPECT_GT(separate.firstBeat(), 0.0);
    EXPECT_NEAR(held.firstBeat(), separate.firstBeat(), 1.0e-6);

    // Back over cells the resting view shows: nothing more to scroll.
    held.press(juce::KeyPress::leftKey);
    EXPECT_FALSE(held.wheel().isActive());
}

TEST(DrumMachineKeyScroll, TheRowsFlyTooAndAPressOnTheGridStopsThem) {
    KeyScrollFixture f;
    f.grid.setSize(1000, 200);
    ASSERT_DOUBLE_EQ(f.grid.getScrollYForTest(), 0.0);
    for (int i = 0; i < f.grid.getLaneCount(); ++i)
        f.press(juce::KeyPress::downKey);
    EXPECT_DOUBLE_EQ(f.grid.getScrollYForTest(), 0.0);
    f.wheel().stepForTest(60.0);
    const double mid = f.grid.getScrollYForTest();
    EXPECT_GT(mid, 0.0);
    const auto at = centreOf(f.grid.gridRegion());
    f.grid.mouseDown(leftClick(f.grid, at));
    EXPECT_FALSE(f.wheel().isActive());
    EXPECT_DOUBLE_EQ(f.grid.getScrollYForTest(), mid);
    f.grid.mouseUp(leftClick(f.grid, at));
}

TEST(DrumMachineKeyScroll, UnderReduceMotionAndAnimationsOffTheViewLandsAtOnce) {
    for (const auto mode : {synth::ui::AnimationMode::reduced, synth::ui::AnimationMode::off}) {
        KeyScrollFixture f(mode);
        f.press(juce::KeyPress::endKey);
        EXPECT_FALSE(f.wheel().isActive());
        EXPECT_NEAR(f.firstBeat(), f.endBeat(), 1.0e-6);
    }
}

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
    drumtest::AnimationModeGuard full(synth::ui::AnimationMode::full);
    drumtest::GrooveFixture f;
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
        drumtest::AnimationModeGuard guard(mode);
        drumtest::GrooveFixture f;
        f.addHits(kKickPitch, {0});
        f.grid.focusStepInForTest().forceAnimateForTest(true);
        f.grid.setFocusCell({f.grid.rowOfPitch(kKickPitch), 0});
        paint(f.grid);
        EXPECT_FLOAT_EQ(f.grid.focusStepInForTest().amount(drumgrid::cellKey(kKickPitch, 0)), 1.0f)
            << static_cast<int>(mode);
    }
}

TEST_F(DrumFocusStepInTest, ALaneBarEasesInWithTheRing) {
    drumtest::AnimationModeGuard full(synth::ui::AnimationMode::full);
    synth::ui::DrumHitLane lane(synth::ui::DrumLaneKind::Loudness);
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
