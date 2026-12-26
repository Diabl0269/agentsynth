// `--automation-parent <pid>`: parsing, the "launcher is gone" decision, and the watch that quits then forces an exit.

#include "AutomationLaunch.h"
#include "TestMode/TestModeParentWatch.h"
#include <atomic>
#include <gtest/gtest.h>

using namespace synth;
using synth::testmode::isLaunchParentGone;
using synth::testmode::ParentWatch;

namespace {
constexpr int kDeadlineMs = 20000; // only a failure waits this long

struct Recorder {
    std::atomic<bool> gone{false};
    std::atomic<int> polls{0}, quits{0}, exits{0};
    juce::WaitableEvent polled, quit, exited;

    ParentWatch::Actions actions() {
        return {[this] {
                    if (++polls >= 3)
                        polled.signal();
                    return gone.load();
                },
                [this] {
                    ++quits;
                    quit.signal();
                },
                [this] {
                    ++exits;
                    exited.signal();
                }};
    }
};
} // namespace

TEST(TestModeParentWatch, ParsesThePidAfterTheFlag) {
    EXPECT_EQ(automationParentPidFromArgs({"app", "--automation", "0", "--automation-parent", "4321"}), 4321);
    EXPECT_EQ(automationParentPidFromArgs({"--automation-parent", "2", "--automation", "0"}), 2);
}

TEST(TestModeParentWatch, RefusesAMissingOrBadPid) {
    for (const auto* bad : {"", "0", "1", "-5", "12a", "4.2", "1234567890", "--no-keychain"})
        EXPECT_FALSE(automationParentPidFromArgs({"--automation", "0", "--automation-parent", bad}).has_value()) << bad;
    EXPECT_FALSE(automationParentPidFromArgs({"--automation", "0", "--automation-parent"}).has_value());
    EXPECT_FALSE(automationParentPidFromArgs({"--automation", "0"}).has_value());
}

TEST(TestModeParentWatch, NothingIsWatchedWithoutAutomation) {
    EXPECT_FALSE(automationParentPidFromArgs({"app", "--automation-parent", "4321"}).has_value());
}

TEST(TestModeParentWatch, TheLauncherIsGoneWhenItsPidIsOrTheParentChanged) {
    EXPECT_FALSE(isLaunchParentGone(true, 4321, 4321));
    EXPECT_TRUE(isLaunchParentGone(false, 4321, 4321));
    EXPECT_TRUE(isLaunchParentGone(true, 4321, 1)); // a reused or unreaped pid cannot hide the reparenting
    EXPECT_TRUE(isLaunchParentGone(false, 4321, 1));
    EXPECT_FALSE(isLaunchParentGone(true, 99, 99)); // started through a wrapper: the parent is not the launcher
}

TEST(TestModeParentWatch, NothingHappensWhileTheLauncherLives) {
    Recorder recorder;
    {
        ParentWatch watch(recorder.actions(), 1, 1);
        ASSERT_TRUE(recorder.polled.wait(kDeadlineMs));
    }
    EXPECT_EQ(recorder.quits, 0);
    EXPECT_EQ(recorder.exits, 0);
}

TEST(TestModeParentWatch, QuitsOnceThenForcesAnExitThatStalls) {
    Recorder recorder;
    recorder.gone = true;
    ParentWatch watch(recorder.actions(), 1, 1);
    ASSERT_TRUE(recorder.exited.wait(kDeadlineMs));
    EXPECT_EQ(recorder.quits, 1);
    EXPECT_EQ(recorder.exits, 1);
}

TEST(TestModeParentWatch, AQuitThatFinishesInTimeIsNeverForced) {
    Recorder recorder;
    recorder.gone = true;
    const auto started = juce::Time::getMillisecondCounter();
    {
        ParentWatch watch(recorder.actions(), 1, 10 * kDeadlineMs);
        ASSERT_TRUE(recorder.quit.wait(kDeadlineMs));
    }
    EXPECT_EQ(recorder.exits, 0);
    EXPECT_LT(juce::Time::getMillisecondCounter() - started, static_cast<juce::uint32>(kDeadlineMs));
}
