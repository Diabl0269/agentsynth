// The command registry, run to completion on the test's own message thread: the same steps the socket thread hands
// over one at a time.

#include "../UniqueTempDir.h"
#include "TestMode/TestModeComponents.h"
#include "TestModeRig.h"
#include "UI/Layout/KeyGlide/KeyGlideHost.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/ReducedMotion.h"

using namespace synth::testmode;
using testmode_rig::args;
using testmode_rig::Rig;
using testmode_rig::run;

TEST(TestModeCommands, TheRegistryHasEveryProtocolCommand) {
    const auto names = CommandTable::standard().names();
    for (const char* name : {"ping",
                             "list",
                             "click",
                             "wheel",
                             "magnify",
                             "hover",
                             "resizeWindow",
                             "mouseDown",
                             "mouseMoveHeld",
                             "mouseUp",
                             "drag",
                             "key",
                             "getState",
                             "screenshot",
                             "openProject",
                             "saveProject",
                             "waitForIdle",
                             "quit",
                             "trackPresentedFrame",
                             "checkStalePixels",
                             "requestQuit",
                             "keyDown",
                             "keyUp",
                             "holdModifiers",
                             "audioPump",
                             "slowMotion"})
        EXPECT_TRUE(names.contains(name)) << name;
    EXPECT_EQ(CommandTable::standard().find("nope"), nullptr);
}

TEST(TestModeCommands, SlowMotionSetsTheFilmScaleClampsItAndRefusesAMissingFactor) {
    EXPECT_EQ(run("slowMotion", args({})).state, StepResult::State::failed);
    const auto slowed = run("slowMotion", args({{"factor", 8}}));
    ASSERT_EQ(slowed.state, StepResult::State::done) << slowed.error;
    EXPECT_FLOAT_EQ(static_cast<float>(static_cast<double>(slowed.value["factor"])), 8.0f);
    EXPECT_FLOAT_EQ(synth::ui::motionFilmScale(), 8.0f);
    const auto clamped = run("slowMotion", args({{"factor", 99}}));
    EXPECT_FLOAT_EQ(static_cast<float>(static_cast<double>(clamped.value["factor"])), synth::ui::kMaxMotionFilmScale);
    ASSERT_EQ(run("slowMotion", args({{"factor", 1}})).state, StepResult::State::done);
    EXPECT_FLOAT_EQ(synth::ui::motionFilmScale(), 1.0f);
}

TEST(TestModeCommands, HeldMouseStepsLeaveTheButtonDownUntilTheRelease) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    struct Recorder : juce::MouseListener {
        int downs = 0, drags = 0, ups = 0;
        void mouseDown(const juce::MouseEvent&) override { ++downs; }
        void mouseDrag(const juce::MouseEvent&) override { ++drags; }
        void mouseUp(const juce::MouseEvent&) override { ++ups; }
    } recorder;
    rig.left.addMouseListener(&recorder, false);
    EXPECT_EQ(run("mouseDown", args({{"id", "left"}, {"x", 5}, {"y", 5}})).state, StepResult::State::done);
    EXPECT_EQ(recorder.downs, 1);
    EXPECT_EQ(run("mouseMoveHeld", args({{"id", "left"}, {"x", 25}, {"y", 5}})).state, StepResult::State::done);
    EXPECT_EQ(recorder.drags, 1);
    EXPECT_EQ(recorder.ups, 0) << "the button is still down, so a scenario can look";
    EXPECT_EQ(run("mouseUp", args({{"id", "left"}, {"x", 25}, {"y", 5}})).state, StepResult::State::done);
    EXPECT_EQ(recorder.ups, 1);
    rig.left.removeMouseListener(&recorder);
    EXPECT_EQ(run("mouseDown", args({{"id", "nope"}})).state, StepResult::State::failed);
}

TEST(TestModeCommands, AHeldPressWithTwoClicksIsTheSecondPressOfADoubleClick) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    struct Recorder : juce::MouseListener {
        std::vector<int> pressCounts;
        int ups = 0, doubleClicks = 0;
        void mouseDown(const juce::MouseEvent& e) override { pressCounts.push_back(e.getNumberOfClicks()); }
        void mouseUp(const juce::MouseEvent&) override { ++ups; }
        void mouseDoubleClick(const juce::MouseEvent&) override { ++doubleClicks; }
    } recorder;
    rig.left.addMouseListener(&recorder, false);
    const auto pressed = run("mouseDown", args({{"id", "left"}, {"x", 5}, {"y", 5}, {"clicks", 2}}));
    EXPECT_EQ(pressed.state, StepResult::State::done) << pressed.error;
    EXPECT_EQ(recorder.pressCounts, (std::vector<int>{1, 2}));
    EXPECT_EQ(recorder.ups, 1) << "the second press is still held";
    EXPECT_EQ(recorder.doubleClicks, 0);
    EXPECT_EQ(run("mouseUp", args({{"id", "left"}, {"x", 5}, {"y", 5}})).state, StepResult::State::done);
    EXPECT_EQ(recorder.doubleClicks, 1) << "it arrives with the second release";
    rig.left.removeMouseListener(&recorder);
}

TEST(TestModeCommands, PingReportsThePid) {
    const auto r = run("ping", args({}));
    ASSERT_EQ(r.state, StepResult::State::done);
    EXPECT_GT(static_cast<int>(r.value["pid"]), 0);
}

TEST(TestModeCommands, ClickDefaultsToTheCentreAndReportsThePoint) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("click", args({{"id", "left"}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(static_cast<int>(r.value["point"]["x"]), 50);
    EXPECT_EQ(rig.left.downs, 1);
    EXPECT_EQ(rig.left.ups, 1);
}

namespace {
// Destroys itself inside its own press or release, as a chip's x does, and leaves another component in the freed block.
struct Doomed : juce::Component {
    std::unique_ptr<Doomed>& holder;
    const bool onPress;
    Doomed(std::unique_ptr<Doomed>& h, bool press, const juce::String& id)
        : holder(h)
        , onPress(press) {
        setComponentID(id);
    }
    void die() {
        auto& slot = holder;
        const bool press = onPress;
        slot.reset(); // nothing of this is touched past here
        slot = std::make_unique<Doomed>(slot, press, "successor");
    }
    void mouseDown(const juce::MouseEvent&) override {
        if (onPress)
            die();
    }
    void mouseUp(const juce::MouseEvent&) override {
        if (!onPress)
            die();
    }
};
} // namespace

// Regression test for FRO2812: a click on a control that its own click destroys read the freed component afterwards,
// and the app died with a segfault mid-scenario.
TEST(TestModeCommands, AClickThatDestroysItsTargetStillReportsItsId) {
    for (const bool onPress : {false, true}) {
        Rig rig;
        std::unique_ptr<Doomed> doomed;
        doomed = std::make_unique<Doomed>(doomed, onPress, "doomed");
        rig.addAndMakeVisible(*doomed);
        doomed->setBounds(260, 10, 40, 40);
        if (!rig.show())
            GTEST_SKIP() << "no native window in this environment";
        const auto r = run("click", args({{"id", "doomed"}}));
        ASSERT_EQ(r.state, StepResult::State::done) << (onPress ? "on press: " : "on release: ") << r.error;
        EXPECT_EQ(r.value["id"].toString(), "doomed") << (onPress ? "on press" : "on release");
    }
}

TEST(TestModeCommands, MagnifyPinchesTheComponentUnderThePointer) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("magnify", args({{"id", "left"}, {"scale", 1.25}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(rig.left.pinches, 1);
    EXPECT_FLOAT_EQ(rig.left.lastPinch, 1.25f);
    EXPECT_EQ(rig.right.pinches, 0);
    EXPECT_EQ(run("magnify", args({{"id", "left"}})).state, StepResult::State::failed) << "a pinch needs its scale";
}

TEST(TestModeCommands, WheelReachesTheComponentUnderThePointerWithItsDelta) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("wheel", args({{"id", "left"}, {"dy", 0.25}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(rig.left.wheels, 1);
    EXPECT_FLOAT_EQ(rig.left.lastWheelY, 0.25f);
    EXPECT_EQ(rig.right.wheels, 0);
}

TEST(TestModeCommands, HoverRestsThePointerOnAComponentWithoutPressing) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("hover", args({{"id", "left"}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_GE(rig.left.enters, 1);
    EXPECT_EQ(rig.left.downs, 0);
    EXPECT_EQ(run("hover", args({{"id", "nope"}})).state, StepResult::State::failed);
}

TEST(TestModeCommands, ClickTakesAPointButtonClicksAndMods) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    juce::Array<juce::var> mods;
    mods.add("shift");
    const auto r =
        run("click", args({{"id", "right"}, {"x", 5}, {"y", 6}, {"button", "right"}, {"clicks", 2}, {"mods", mods}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(rig.right.downs, 2);
    EXPECT_EQ(rig.right.doubleClicks, 1);
    EXPECT_TRUE(rig.right.downMods.isRightButtonDown());
    EXPECT_TRUE(rig.right.downMods.isShiftDown());
}

TEST(TestModeCommands, ClickOnAMissingIdOrBadModifierFails) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    EXPECT_EQ(run("click", args({{"id", "nope"}})).state, StepResult::State::failed);
    EXPECT_EQ(run("click", args({})).state, StepResult::State::failed);
    juce::Array<juce::var> mods;
    mods.add("hyper");
    EXPECT_EQ(run("click", args({{"id", "left"}, {"mods", mods}})).state, StepResult::State::failed);
}

TEST(TestModeCommands, ModsMayBeASingleString) {
    // Regression test for FRO1313: a string "shift" was read as no modifiers at all.
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("click", args({{"id", "left"}, {"mods", "shift"}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_TRUE(rig.left.downMods.isShiftDown());
}

TEST(TestModeCommands, AnUnknownOrMalformedModifierIsAnErrorNamingIt) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    for (const char* command : {"click", "drag"}) {
        const auto base = std::string(command) == "click"
                              ? juce::var(args({{"id", "left"}, {"mods", "hyper"}}))
                              : juce::var(args({{"from", "left"}, {"to", "right"}, {"mods", "hyper"}}));
        const auto r = run(command, base);
        EXPECT_EQ(r.state, StepResult::State::failed) << command;
        EXPECT_TRUE(r.error.contains("hyper")) << command << ": " << r.error;
    }
    const auto number = run("click", args({{"id", "left"}, {"mods", 3}}));
    EXPECT_EQ(number.state, StepResult::State::failed);
    EXPECT_TRUE(number.error.contains("mods")) << number.error;
    EXPECT_EQ(rig.left.downs, 0);
}

TEST(TestModeCommands, DragTakesAStringModifierToo) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("drag", args({{"from", "left"}, {"to", "right"}, {"steps", 4}, {"mods", "alt"}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_TRUE(rig.left.downMods.isAltDown());
}

TEST(TestModeCommands, DragPressesMovesInStepsAndReleases) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("drag", args({{"from", "left"}, {"to", "right"}, {"steps", 8}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(rig.left.downs, 1);
    EXPECT_GE(rig.left.drags, 4);
    EXPECT_EQ(rig.left.ups, 1);
}

TEST(TestModeCommands, KeyReachesTheFocusedComponentOrTheWindow) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("key", args({{"keys", "space"}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(rig.keys + rig.left.keys + rig.right.keys, 1);
    EXPECT_EQ(run("key", args({{"keys", "hyper+q"}})).state, StepResult::State::failed);
}

TEST(TestModeCommands, KeyDownHoldsAnArrowForEveryKeyHoldUntilKeyUp) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto host = synth::ui::makeDefaultKeyGlideHost();
    const auto r = run("keyDown", args({{"keys", "alt+right"}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(rig.keys + rig.left.keys + rig.right.keys, 1) << "the press itself arrives once";
    EXPECT_TRUE(host.isArrowDown(juce::KeyPress::rightKey)) << "and the arrow then reads as held";
    EXPECT_FALSE(host.isArrowDown(juce::KeyPress::leftKey));
    EXPECT_TRUE(host.isAltDown());
    EXPECT_FALSE(host.isShiftDown());
    EXPECT_EQ(run("keyUp", args({{"keys", "right"}})).state, StepResult::State::done);
    EXPECT_FALSE(synth::ui::heldKeys().has_value()) << "the last arrow up hands the keys back to the keyboard";
    EXPECT_EQ(run("keyDown", args({{"keys", "space"}})).state, StepResult::State::failed) << "arrows only";
    EXPECT_FALSE(synth::ui::heldKeys().has_value());
    EXPECT_EQ(run("keyUp", args({})).state, StepResult::State::done);
}

TEST(TestModeCommands, HoldModifiersChangesOnlyTheHeldKeysAndKeepsThePointerAndButton) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    ASSERT_EQ(run("mouseDown", args({{"id", "left"}, {"x", 5}, {"y", 5}})).state, StepResult::State::done);
    const auto before = synth::ui::pointerPosition();
    const int keysBefore = rig.keys + rig.left.keys + rig.right.keys;
    const auto held = run("holdModifiers", args({{"mods", "alt"}}));
    ASSERT_EQ(held.state, StepResult::State::done) << held.error;
    const auto mods = synth::ui::currentModifiers();
    EXPECT_TRUE(mods.isAltDown());
    EXPECT_TRUE(mods.isLeftButtonDown()) << "the held mouse button stays";
    EXPECT_EQ(synth::ui::pointerPosition(), before) << "and so does the pointer";
    EXPECT_EQ(rig.keys + rig.left.keys + rig.right.keys, keysBefore) << "no key event is sent";

    ASSERT_EQ(run("holdModifiers", args({{"mods", juce::Array<juce::var>()}})).state, StepResult::State::done);
    EXPECT_FALSE(synth::ui::currentModifiers().isAltDown()) << "an empty list lets go";
    EXPECT_TRUE(synth::ui::currentModifiers().isLeftButtonDown());
    EXPECT_EQ(run("holdModifiers", args({{"mods", "hyper"}})).state, StepResult::State::failed);
    EXPECT_EQ(run("mouseUp", args({{"id", "left"}, {"x", 5}, {"y", 5}})).state, StepResult::State::done);
}

TEST(TestModeCommands, GetStateReadsAControl) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("getState", args({{"id", "volume"}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(static_cast<double>(r.value["value"]), 4.0);
    EXPECT_EQ(run("getState", args({{"id", "nope"}})).state, StepResult::State::failed);
}

TEST(TestModeCommands, ListReturnsTheTreeBelowARoot) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("list", args({{"root", "rigWindow"}, {"depth", 2}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(r.value["id"].toString(), "");
    EXPECT_GE(r.value["children"].getArray()->size(), 6);
    EXPECT_EQ(run("list", args({})).value.getArray() != nullptr, true);
}

TEST(TestModeCommands, ScreenshotWritesAPngOfTheComponentSize) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto dir = synth::test::uniqueTempFile("testmode-shot-tests");
    dir.deleteRecursively();
    const auto file = dir.getChildFile("nested").getChildFile("left.png"); // parent folders are created
    const auto r = run("screenshot", args({{"id", "left"}, {"path", file.getFullPathName()}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_EQ(static_cast<int>(r.value["width"]), 100);
    EXPECT_EQ(static_cast<int>(r.value["height"]), 100);
    const auto image = juce::ImageFileFormat::loadFrom(file);
    ASSERT_TRUE(image.isValid());
    EXPECT_EQ(image.getWidth(), 100);

    const auto big = run("screenshot", args({{"id", "left"}, {"path", file.getFullPathName()}, {"scale", 2}}));
    EXPECT_EQ(static_cast<int>(big.value["width"]), 200);

    EXPECT_EQ(run("screenshot", args({{"id", "left"}, {"path", "relative.png"}})).state, StepResult::State::failed);
    dir.deleteRecursively();
}

TEST(TestModeCommands, OpenProjectNeedsAMainWindowAndABundle) {
    Rig rig; // a window, but not the app's
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    EXPECT_EQ(run("openProject", args({{"path", "/nonexistent.agsproj"}})).state, StepResult::State::failed);
    EXPECT_EQ(run("saveProject", args({{"path", "/nonexistent/not-a-bundle.json"}})).state, StepResult::State::failed);
}

TEST(TestModeCommands, AudioPumpNeedsTheAppsMainWindowAndSaysWhatItTakes) {
    Rig rig; // a window, but not the app's
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto noWindow = run("audioPump", args({{"run", true}}));
    EXPECT_EQ(noWindow.state, StepResult::State::failed);
    EXPECT_TRUE(noWindow.error.contains("main window")) << noWindow.error;
}

TEST(TestModeCommands, WaitForIdleReturnsOnceNothingAnimates) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    const auto r = run("waitForIdle", args({{"settleMs", 30}, {"timeoutMs", 3000}}));
    EXPECT_EQ(r.state, StepResult::State::done) << r.error;
}

TEST(TestModeCommands, WaitForIdleWaitsOutARunningAnimation) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    juce::Desktop::getInstance().getAnimator().animateComponent(&rig.left, {10, 10, 160, 100}, 1.0f, 250, false, 1.0,
                                                                1.0);
    // Animations are never switched off by this test, so the animator has real work to wait for.
    ASSERT_TRUE(juce::Desktop::getInstance().getAnimator().isAnimating());
    const auto r = run("waitForIdle", args({{"settleMs", 30}, {"timeoutMs", 3000}}));
    ASSERT_EQ(r.state, StepResult::State::done) << r.error;
    EXPECT_GE(static_cast<double>(r.value["waitedMs"]), 100.0);
    EXPECT_FALSE(juce::Desktop::getInstance().getAnimator().isAnimating());
}

// The rig's window never hands its paints to the presented frame, so any change it draws is, to the frame, a pixel no
// repaint reached: what a missing repaint looks like in the app.
TEST(TestModeCommands, CheckStalePixelsFailsOnWhatNoPresentedPaintReachedAndSavesThePictures) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    if (findMainWindow() != &rig)
        GTEST_SKIP() << "another top-level window is first on the desktop";
    EXPECT_EQ(run("checkStalePixels", args({})).state, StepResult::State::failed) << "not following yet";
    ASSERT_EQ(run("trackPresentedFrame", args({})).state, StepResult::State::done);
    const auto clean = run("checkStalePixels", args({{"settleMs", 0}}));
    ASSERT_EQ(clean.state, StepResult::State::done) << clean.error;
    EXPECT_EQ(static_cast<int>(clean.value["differing"]), 0);

    const auto dir = synth::test::uniqueTempFile("testmode-stale-tests");
    dir.deleteRecursively();
    rig.label.setText("a much longer greeting", juce::dontSendNotification);
    const auto stale = run("checkStalePixels", args({{"settleMs", 60}, {"dir", dir.getFullPathName()}}));
    ASSERT_EQ(stale.state, StepResult::State::failed);
    EXPECT_TRUE(stale.error.contains("pixels differ from a full repaint")) << stale.error;
    for (const char* name : {"presented.png", "full-repaint.png", "differences.png"})
        EXPECT_TRUE(dir.getChildFile(name).existsAsFile()) << name;
    const auto masked = args({{"settleMs", 0}, {"ignore", juce::Array<juce::var>{"greeting"}}});
    EXPECT_EQ(run("checkStalePixels", masked).state, StepResult::State::done)
        << "a failure starts the next check clean";
    EXPECT_EQ(run("trackPresentedFrame", args({{"stop", true}})).state, StepResult::State::done);
    dir.deleteRecursively();
}
