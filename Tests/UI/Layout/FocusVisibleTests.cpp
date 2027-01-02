// FocusVisibleTests.cpp -- the one answer every focus ring reads (Source/UI/Layout/FocusVisible.h): a mouse press hides
// the rings, the next key shows them, and a text field or a combo box keeps its own either way. Real presses and keys
// through a window's peer; the sweep over the app's own controls is ReachSweepTests.cpp.
#include "NativeWindowTestGuard.h"
#include "ReachSweepPress.h"
#include "UI/Layout/FocusRing.h"
#include <gtest/gtest.h>

namespace {

using synth::test::real_keys::deliver;
using synth::test::real_keys::takeFocus;

// A control that takes every key it is given.
struct GreedyKeys : juce::Component {
    GreedyKeys() { setWantsKeyboardFocus(true); }
    bool keyPressed(const juce::KeyPress&) override { return true; }
};

class FocusVisible : public ::testing::Test {
protected:
    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        if (nativeWindowsAbortHere())
            GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
        synth::ui::installFocusVisible();
        int y = 0;
        for (auto* c : std::initializer_list<juce::Component*>{&button_, &other_, &text_, &combo_, &greedy_}) {
            c->setWantsKeyboardFocus(true);
            window_.addAndMakeVisible(c);
            c->setBounds(10, 10 + 30 * y++, 120, 24);
        }
        window_.addAndMakeVisible(plain_);
        plain_.setBounds(140, 10, 40, 24);
        window_.setSize(200, 200);
        window_.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        window_.setVisible(true);
        ready_ = takeFocus(button_);
        synth::test::flushMessageQueue();
        if (!ready_)
            GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    }

    void click(juce::Component& c, juce::ModifierKeys mods = {},
               synth::testmode::Button button = synth::testmode::Button::left) {
        juce::String error;
        ASSERT_TRUE(synth::testmode::click(c, c.getLocalBounds().getCentre(), button, 1, mods, error)) << error;
        synth::test::flushMessageQueue();
    }
    void rightClick(juce::Component& c) { click(c, {}, synth::testmode::Button::right); }
    static void key(juce::Component& c, juce::KeyPress press = juce::KeyPress(juce::KeyPress::F13Key)) {
        deliver(c, press);
    }

    const synth::test::reach::IgnoreWindowOrder ignoreWindowOrder_;
    juce::Component window_;
    juce::TextButton button_{"One"}, other_{"Two"};
    juce::TextEditor text_;
    juce::ComboBox combo_;
    GreedyKeys greedy_;
    juce::Component plain_; // takes no focus: a press on it leaves the keys where they were
    bool ready_ = false;
};

} // namespace

// Regression test for FRO2151: a pressed control drew the ring meant for the keyboard.
TEST_F(FocusVisible, APressMovesFocusWithoutARingAndTheNextKeyShowsIt) {
    EXPECT_TRUE(synth::ui::showsFocusRing(button_)) << "focus the keyboard gave shows";
    click(other_);
    ASSERT_TRUE(other_.hasKeyboardFocus(false));
    EXPECT_FALSE(synth::ui::showsFocusRing(other_));
    key(other_);
    EXPECT_TRUE(synth::ui::showsFocusRing(other_));
    click(other_);
    EXPECT_FALSE(synth::ui::showsFocusRing(other_)) << "a press on the control that already has the keys hides it too";
    key(other_, juce::KeyPress(juce::KeyPress::tabKey));
    auto* next = juce::Component::getCurrentlyFocusedComponent();
    ASSERT_NE(next, nullptr);
    EXPECT_NE(next, &other_);
    EXPECT_TRUE(synth::ui::showsFocusRing(*next)) << "Tab after a press shows the ring where it lands";
}

TEST_F(FocusVisible, AKeyTheControlConsumesStillShowsTheRing) {
    click(greedy_);
    ASSERT_TRUE(greedy_.hasKeyboardFocus(false));
    EXPECT_FALSE(synth::ui::showsFocusRing(greedy_));
    key(greedy_);
    EXPECT_TRUE(synth::ui::showsFocusRing(greedy_));
}

TEST_F(FocusVisible, ARightPressShowsTheRingOnWhatItPressedAndALeftPressHidesIt) {
    click(button_);
    ASSERT_FALSE(synth::ui::showsFocusRing(button_));
    rightClick(other_);
    ASSERT_TRUE(other_.hasKeyboardFocus(false));
    EXPECT_TRUE(synth::ui::showsFocusRing(other_));
    click(other_);
    EXPECT_FALSE(synth::ui::showsFocusRing(other_));
    rightClick(other_);
    EXPECT_TRUE(synth::ui::showsFocusRing(other_)) << "also when the control already had the keys";
}

TEST_F(FocusVisible, ARightPressOnSomethingThatTakesNoFocusLightsNoRingElsewhere) {
    plain_.setMouseClickGrabsKeyboardFocus(false);
    click(button_);
    rightClick(plain_);
    ASSERT_TRUE(button_.hasKeyboardFocus(false)) << "the press left the keys where they were";
    EXPECT_FALSE(synth::ui::showsFocusRing(button_));
    key(button_);
    ASSERT_TRUE(synth::ui::showsFocusRing(button_));
    rightClick(plain_);
    EXPECT_FALSE(synth::ui::focusMarksShown()) << "nor does it keep the ring a key had put there";
}

// The mixer's strips hand the keys to their panel from a mouse listener that runs after every global one, so the ring
// has to follow a focus change that comes after the press was heard.
TEST_F(FocusVisible, ARightPressWhosePanelTakesTheKeysLaterStillShowsTheRing) {
    struct Panel : juce::Component {
        Panel() {
            setWantsKeyboardFocus(true);
            addAndMakeVisible(part);
            part.setBounds(4, 4, 30, 16);
            part.setMouseClickGrabsKeyboardFocus(false);
            part.addMouseListener(this, false);
        }
        void mouseDown(const juce::MouseEvent& e) override {
            if (e.eventComponent == &part)
                grabKeyboardFocus();
        }
        juce::Component part;
    } panel;
    window_.addAndMakeVisible(panel);
    panel.setBounds(140, 60, 40, 24);
    click(button_);
    rightClick(panel.part);
    ASSERT_TRUE(panel.hasKeyboardFocus(false));
    EXPECT_TRUE(synth::ui::focusMarksShown());
    click(panel.part);
    EXPECT_FALSE(synth::ui::focusMarksShown());

    // Only until the next press: focus moved by the app afterwards does not light the ring of a left press.
    ASSERT_TRUE(takeFocus(button_));
    synth::test::flushMessageQueue();
    EXPECT_FALSE(synth::ui::focusMarksShown());
    window_.removeChildComponent(&panel);
}

TEST_F(FocusVisible, AMenuTheRightPressOpenedLeavesTheRingOn) {
    struct WithMenu : juce::Component {
        WithMenu() { setWantsKeyboardFocus(true); }
        void mouseDown(const juce::MouseEvent& e) override {
            if (!e.mods.isPopupMenu())
                return;
            juce::PopupMenu menu;
            menu.addItem(1, "One");
            menu.showMenuAsync(juce::PopupMenu::Options().withTargetComponent(this));
        }
    } control;
    window_.addAndMakeVisible(control);
    control.setBounds(140, 60, 40, 24);
    click(button_);
    juce::String error;
    synth::testmode::MouseStep step{&control, {10, 10}};
    step.button = synth::testmode::Button::right;
    synth::testmode::sendMouse(step, error);
    step.buttonDown = true;
    ASSERT_TRUE(synth::testmode::sendMouse(step, error)) << error;
    synth::test::flushMessageQueue();
    EXPECT_NE(juce::Component::getCurrentlyModalComponent(), nullptr) << "the menu is open";
    EXPECT_TRUE(synth::ui::focusMarksShown()) << "while the menu is open";
    synth::test::keyboard_sweep::closeMenus();
    step.buttonDown = false;
    synth::testmode::sendMouse(step, error);
    synth::test::flushMessageQueue();
    EXPECT_TRUE(synth::ui::showsFocusRing(control)) << "and after it";
    window_.removeChildComponent(&control);
}

TEST_F(FocusVisible, ATextFieldKeepsItsRingAfterAPress) {
    click(text_);
    ASSERT_TRUE(text_.hasKeyboardFocus(true));
    EXPECT_FALSE(synth::ui::focusMarksShown());
    EXPECT_TRUE(synth::ui::showsFocusRing(text_)) << "typing goes there";
    ASSERT_TRUE(takeFocus(combo_));
    EXPECT_TRUE(synth::ui::showsFocusRing(combo_));
}

// Regression test for FRO3372: any key showed the ring, undo and copy included.
TEST_F(FocusVisible, AShortcutLeavesTheMarksAsTheyAreAndANavigationChordShowsThem) {
    constexpr int kCmd = juce::ModifierKeys::commandModifier, kCtrl = juce::ModifierKeys::ctrlModifier;
    const auto chord = [](int code, int mods) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); };
    click(greedy_);
    for (const auto& press : {chord('z', kCmd), chord('z', kCmd | juce::ModifierKeys::shiftModifier), chord('r', kCtrl),
                              chord(juce::KeyPress::backspaceKey, kCmd)}) {
        key(greedy_, press);
        EXPECT_FALSE(synth::ui::focusMarksShown()) << press.getTextDescription();
    }
    for (const int code : {juce::KeyPress::leftKey, juce::KeyPress::upKey, juce::KeyPress::tabKey,
                           juce::KeyPress::homeKey, juce::KeyPress::endKey, juce::KeyPress::pageDownKey}) {
        click(greedy_);
        key(greedy_, chord(code, kCmd));
        EXPECT_TRUE(synth::ui::focusMarksShown()) << chord(code, kCmd).getTextDescription();
    }
    key(greedy_, chord('c', kCmd));
    EXPECT_TRUE(synth::ui::focusMarksShown()) << "a ring already showing stays";
}
