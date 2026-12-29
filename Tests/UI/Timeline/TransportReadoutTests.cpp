// Concern: the transport readout's pure helpers (clock format, lines per mode, mode names and cycle) and the readout
// button itself: click and Return switch the mode, the switch cross-fades, the box keeps its width.
#include "../../TestWait.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Timeline/TransportReadout.h"
#include <gtest/gtest.h>
#include <limits>

using namespace synth::ui;

TEST(TransportReadoutTest, FormatClockTable) {
    EXPECT_EQ(formatClock(0.0, 1), "00:00.0");
    EXPECT_EQ(formatClock(10.0, 1), "00:10.0");
    EXPECT_EQ(formatClock(10.34, 1), "00:10.3");
    EXPECT_EQ(formatClock(205.0, 0), "03:25");
    EXPECT_EQ(formatClock(3661.0, 0), "1:01:01");
}

// Regression test for the rollover kind: rounding the seconds without carrying read 00:60.0.
TEST(TransportReadoutTest, FormatClockCarriesARoundedUpPartIntoTheNext) {
    EXPECT_EQ(formatClock(59.97, 1), "01:00.0");
    EXPECT_EQ(formatClock(59.5, 0), "01:00");
    EXPECT_EQ(formatClock(599.96, 1), "10:00.0");
    EXPECT_EQ(formatClock(3599.96, 1), "1:00:00.0");
    EXPECT_EQ(formatClock(59.9996, 3), "01:00.000");
    EXPECT_EQ(formatClock(1.05, 3), "00:01.050");
    EXPECT_EQ(formatClock(61.00205, 5), "01:01.00205");
}

TEST(TransportReadoutTest, FormatClockReadsZeroForATimeThatIsNotAClockTime) {
    EXPECT_EQ(formatClock(-3.0, 1), "00:00.0");
    EXPECT_EQ(formatClock(std::numeric_limits<double>::quiet_NaN(), 0), "00:00");
    EXPECT_EQ(formatClock(std::numeric_limits<double>::infinity(), 1), "00:00.0");
}

TEST(TransportReadoutTest, LinesFollowTheMode) {
    const juce::String bars = "005.2.000";
    EXPECT_EQ(readoutLinesFor(TimeDisplayMode::Bars, bars, 10.0, 205.0), juce::StringArray{bars});
    EXPECT_EQ(readoutLinesFor(TimeDisplayMode::Time, bars, 10.0, 205.0), juce::StringArray{"00:10.0 / 03:25"});
    EXPECT_EQ(readoutLinesFor(TimeDisplayMode::Both, bars, 10.0, 205.0), (juce::StringArray{bars, "00:10.0 / 03:25"}));
}

TEST(TransportReadoutTest, TheCycleVisitsEveryModeAndComesBack) {
    auto mode = TimeDisplayMode::Bars;
    mode = nextTimeDisplayMode(mode);
    EXPECT_EQ(mode, TimeDisplayMode::Time);
    mode = nextTimeDisplayMode(mode);
    EXPECT_EQ(mode, TimeDisplayMode::Both);
    mode = nextTimeDisplayMode(mode);
    EXPECT_EQ(mode, TimeDisplayMode::Bars);
}

TEST(TransportReadoutTest, TheStoredFormRoundTripsAndAnUnknownTextReadsAsBars) {
    for (const auto mode : {TimeDisplayMode::Bars, TimeDisplayMode::Time, TimeDisplayMode::Both})
        EXPECT_EQ(timeDisplayModeFromString(timeDisplayModeToString(mode)), mode);
    EXPECT_EQ(timeDisplayModeFromString("nonsense"), TimeDisplayMode::Bars);
    EXPECT_EQ(timeDisplayModeFromString(""), TimeDisplayMode::Bars);
    EXPECT_FALSE(timeDisplayShowsClock(TimeDisplayMode::Bars));
    EXPECT_TRUE(timeDisplayShowsClock(TimeDisplayMode::Time));
    EXPECT_TRUE(timeDisplayShowsClock(TimeDisplayMode::Both));
}

TEST(TransportReadoutTest, ReturnSwitchesTheDisplayAndSpaceIsLeftToThePlayKey) {
    TransportReadout readout;
    readout.setSize(124, 31);
    int clicks = 0;
    readout.onClick = [&] { ++clicks; };
    EXPECT_TRUE(readout.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(synth::test::waitUntil([&] { return clicks == 1; }, 2000)) << "Return posts a click";
    EXPECT_FALSE(readout.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey)));
    EXPECT_FALSE(readout.keyPressed(juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_EQ(clicks, 1);
    EXPECT_TRUE(readout.getWantsKeyboardFocus());
    EXPECT_FALSE(readout.getMouseClickGrabsKeyboardFocus());
}

TEST(TransportReadoutTest, SwitchingLinesCrossFadesInsteadOfSwappingTheText) {
    TransportReadout readout;
    readout.setSize(124, 31);
    readout.setLines({"005.2.000"});
    EXPECT_FALSE(readout.isCrossFadingForTest());
    // Off screen nothing animates: the new lines land at once.
    readout.switchLines({"00:10.0 / 03:25"});
    EXPECT_EQ(readout.getText(), "00:10.0 / 03:25");
    EXPECT_DOUBLE_EQ(readout.getCrossFadeForTest(), 1.0);
}

TEST(TransportReadoutTest, ASetLinesThatChangesNothingRepaintsNothing) {
    TransportReadout readout;
    EXPECT_TRUE(readout.setLines({"001.1.000"}));
    EXPECT_FALSE(readout.setLines({"001.1.000"}));
    EXPECT_TRUE(readout.setLines({"001.1.480"}));
}

namespace {
struct AnimateOffScreen {
    AnimateOffScreen() { FadeVisibility::setAnimateOffScreenForTest(true); }
    ~AnimateOffScreen() { FadeVisibility::setAnimateOffScreenForTest(false); }
};
} // namespace

TEST(TransportReadoutTest, WhenItAnimatesTheOldLinesFadeOutWhileTheNewFadeIn) {
    const AnimateOffScreen animate;
    TransportReadout readout;
    readout.setSize(124, 31);
    readout.setLines({"005.2.000"});
    readout.switchLines({"00:10.0 / 03:25"});
    ASSERT_TRUE(readout.isCrossFadingForTest());
    EXPECT_DOUBLE_EQ(readout.getCrossFadeForTest(), 0.0);
    readout.stepCrossFadeForTest(TransportReadout::kCrossFadeMs * 0.5);
    EXPECT_GT(readout.getCrossFadeForTest(), 0.0f);
    EXPECT_LT(readout.getCrossFadeForTest(), 1.0f);
    readout.completeCrossFadeForTest();
    EXPECT_FALSE(readout.isCrossFadingForTest());
    EXPECT_DOUBLE_EQ(readout.getCrossFadeForTest(), 1.0);
    EXPECT_EQ(readout.getText(), "00:10.0 / 03:25");
}
