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
        window_.setSize(200, 200);
        window_.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        window_.setVisible(true);
        ready_ = takeFocus(button_);
        synth::test::flushMessageQueue();
        if (!ready_)
            GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    }

    void click(juce::Component& c, juce::ModifierKeys mods = {}) {
        juce::String error;
        ASSERT_TRUE(
            synth::testmode::click(c, c.getLocalBounds().getCentre(), synth::testmode::Button::left, 1, mods, error))
            << error;
        synth::test::flushMessageQueue();
    }
    static void key(juce::Component& c, juce::KeyPress press = juce::KeyPress(juce::KeyPress::F13Key)) {
        deliver(c, press);
    }

    const synth::test::reach::IgnoreWindowOrder ignoreWindowOrder_;
    juce::Component window_;
    juce::TextButton button_{"One"}, other_{"Two"};
    juce::TextEditor text_;
    juce::ComboBox combo_;
    GreedyKeys greedy_;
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

TEST_F(FocusVisible, ATextFieldKeepsItsRingAfterAPress) {
    click(text_);
    ASSERT_TRUE(text_.hasKeyboardFocus(true));
    EXPECT_FALSE(synth::ui::focusMarksShown());
    EXPECT_TRUE(synth::ui::showsFocusRing(text_)) << "typing goes there";
    ASSERT_TRUE(takeFocus(combo_));
    EXPECT_TRUE(synth::ui::showsFocusRing(combo_));
}
