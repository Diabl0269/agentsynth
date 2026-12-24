// The keyboard scrolls the drum grid as every view jump scrolls: Home, End and the arrows fly the view to the cell they
// focus, a press mid-flight lands where separate presses would, and Reduce Motion, Animations Off and any other move of
// the view end the flight.

#include "DrumMachineGrooveFixture.h"

using drumtest::AnimationModeGuard;
using drumtest::GrooveFixture;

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
