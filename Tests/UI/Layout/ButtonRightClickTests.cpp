// ButtonRightClickTests.cpp -- a popup-menu press (right click, Ctrl-click on macOS) does not work a juce::Button of
// any class, a left click still does, and what asks for its menu on purpose still gets one. Real presses through the
// window's peer (TestModeInput.h). The patch: cmake/patches/juce-button-popup-press.patch. The app-wide sweep of the
// same rule is ReachSweepShell.ARightPressWorksNoButtonInAnyScene.
// Regression test for FRO3618: a right click worked every plain button as a left click does.
#include "NativeWindowTestGuard.h"
#include "TestMode/TestModeInput.h"
#include "UI/ModuleViews/EQBandChip.h"
#include "UI/Timeline/FollowPlayheadButton.h"

#include <gtest/gtest.h>

namespace {

using synth::testmode::Button;

class ButtonRightClick : public NeedsDisplayTest {
protected:
    void SetUp() override {
        NeedsDisplayTest::SetUp();
        if (IsSkipped())
            return;
        ignoreOrder_ = juce::ComponentPeer::ignoreWindowOrderForHitTests;
        juce::ComponentPeer::ignoreWindowOrderForHitTests = true;
        host_.setBounds(0, 0, 200, 80);
        host_.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        host_.setVisible(true);
    }
    void TearDown() override {
        juce::PopupMenu::dismissAllActiveMenus();
        juce::ComponentPeer::ignoreWindowOrderForHitTests = ignoreOrder_;
    }

    void place(juce::Component& c) {
        host_.addAndMakeVisible(c);
        c.setBounds(20, 20, 100, 30);
    }
    static void send(juce::Component& on, juce::Point<int> at, bool down, Button button, juce::ModifierKeys keys = {}) {
        juce::String error;
        synth::testmode::MouseStep step{&on, at, keys, down};
        step.button = button;
        ASSERT_TRUE(synth::testmode::sendMouse(step, error)) << error;
    }
    static void click(juce::Component& on, Button button, juce::ModifierKeys keys = {}) {
        const auto at = on.getLocalBounds().getCentre();
        send(on, at, false, button, keys); // the pointer arrives first
        send(on, at, true, button, keys);
        send(on, at, false, button, keys);
    }
    // A right press, a move inside the button while held, and the release there.
    static void rightDrag(juce::Component& on) {
        const auto at = on.getLocalBounds().getCentre();
        send(on, at, false, Button::right);
        send(on, at, true, Button::right);
        send(on, at.translated(12, 2), true, Button::right);
        send(on, at.translated(12, 2), false, Button::right);
    }

    // Right click, right drag and (on macOS) both Ctrl-clicks leave `b` alone; then a left click works it once.
    void expectOnlyTheLeftClickWorks(juce::Button& b) {
        place(b);
        int clicks = 0;
        b.onClick = [&clicks] { ++clicks; };
        const bool on = b.getToggleState();
        click(b, Button::right);
        EXPECT_EQ(clicks, 0) << "a right click worked it";
        EXPECT_FALSE(b.isDown()) << "a right click left it drawn pressed";
        rightDrag(b);
        EXPECT_EQ(clicks, 0) << "a right drag worked it";
        EXPECT_FALSE(b.isDown()) << "a right drag left it drawn pressed";
#if JUCE_MAC
        const juce::ModifierKeys ctrl(juce::ModifierKeys::ctrlModifier);
        click(b, Button::left, ctrl);
        EXPECT_EQ(clicks, 0) << "a Ctrl-click worked it";
        const auto at = b.getLocalBounds().getCentre();
        send(b, at, true, Button::left, ctrl);
        send(b, at, false, Button::left); // Ctrl let go before the button
        EXPECT_EQ(clicks, 0) << "a Ctrl-click with Ctrl let go first worked it";
        EXPECT_FALSE(b.isDown());
#endif
        EXPECT_EQ(b.getToggleState(), on);
        click(b, Button::left);
        EXPECT_EQ(clicks, 1) << "a left click still works it";
        b.onClick = nullptr;
    }

    juce::Component host_;

private:
    bool ignoreOrder_ = false;
};

} // namespace

TEST_F(ButtonRightClick, ATextButtonWorksOnTheLeftButtonOnly) {
    juce::TextButton b("Add");
    expectOnlyTheLeftClickWorks(b);
}

TEST_F(ButtonRightClick, AToggleButtonFlipsOnTheLeftButtonOnly) {
    juce::ToggleButton b("Mute");
    expectOnlyTheLeftClickWorks(b);
}

TEST_F(ButtonRightClick, ADrawableButtonWorksOnTheLeftButtonOnly) {
    juce::DrawableButton b("Delete", juce::DrawableButton::ImageFitted);
    b.setClickingTogglesState(true);
    expectOnlyTheLeftClickWorks(b);
}

TEST_F(ButtonRightClick, AButtonThatFiresOnThePressWorksOnTheLeftButtonOnly) {
    juce::TextButton b("Tap");
    b.setTriggeredOnMouseDown(true);
    expectOnlyTheLeftClickWorks(b);
}

TEST_F(ButtonRightClick, AButtonWhoseClickOnlyOpensAMenuStillTakesARightClick) {
    juce::TextButton b("Load");
    b.setTriggeredByPopupMenuClicks(true);
    place(b);
    int clicks = 0;
    b.onClick = [&clicks] { ++clicks; };
    click(b, Button::right);
    EXPECT_EQ(clicks, 1);
}

TEST_F(ButtonRightClick, ARightPressStillOpensAnEqChipsMenuAndNeverPressesTheChip) {
    synth::ui::EQBandChip chip(0);
    place(chip);
    int menus = 0, presses = 0;
    chip.onContextMenu = [&menus] { ++menus; };
    chip.onPress = [&presses] { ++presses; };
    click(chip, Button::right);
    EXPECT_EQ(menus, 1);
    EXPECT_EQ(presses, 0);
    click(chip, Button::left);
    EXPECT_EQ(presses, 1);
}

#if JUCE_MAC
// The Follow button keeps a popup press to itself, so juce::Button never sees it go down. Ctrl let go while the button
// is still held must not turn the rest of that press into a click.
TEST_F(ButtonRightClick, CtrlLetGoDuringAPressTheButtonKeptToItselfClicksNothing) {
    synth::ui::FollowPlayheadButton follow("Follow Playhead");
    place(follow);
    int menus = 0, clicks = 0;
    follow.showMenuHook = [&menus](juce::PopupMenu&) { ++menus; };
    follow.onClick = [&clicks] { ++clicks; };
    const juce::ModifierKeys ctrl(juce::ModifierKeys::ctrlModifier);
    const auto at = follow.getLocalBounds().getCentre();
    send(follow, at, false, Button::left, ctrl);
    send(follow, at, true, Button::left, ctrl);
    send(follow, at.translated(2, 0), true, Button::left);
    send(follow, at.translated(2, 0), false, Button::left);
    EXPECT_EQ(menus, 1);
    EXPECT_EQ(clicks, 0);
    EXPECT_FALSE(follow.isDown());
}
#endif

TEST_F(ButtonRightClick, ARightPressStillOpensTheFollowMenuAndDoesNotToggle) {
    synth::ui::FollowPlayheadButton follow("Follow Playhead");
    place(follow);
    int menus = 0, clicks = 0;
    follow.showMenuHook = [&menus](juce::PopupMenu&) { ++menus; };
    follow.onClick = [&clicks] { ++clicks; };
    click(follow, Button::right);
    EXPECT_EQ(menus, 1);
    EXPECT_EQ(clicks, 0);
    EXPECT_FALSE(follow.isDown());
}
