// ConfirmDialogKeyTests.cpp -- the keys of a warning window, delivered through the window's own peer as the system
// delivers them: Left/Right move the ring between the buttons, Return presses only the ringed one, and no button is
// left with a window-wide Return shortcut (which would click it a second time when the key is released).
#include "../Layout/NativeWindowTestGuard.h"
#include "../Layout/RealKeyDelivery.h"
#include "UI/Chrome/ConfirmDontAskDialog.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <gtest/gtest.h>
#include <optional>

namespace keys = synth::test::real_keys;
using synth::ui::ConfirmChoice;

namespace {

const juce::KeyPress kLeft(juce::KeyPress::leftKey);
const juce::KeyPress kRight(juce::KeyPress::rightKey);

class ConfirmDialogKeys : public NeedsDisplayTest {
protected:
    void open() {
        synth::ui::showConfirmChoice(
            {"Delete macro?", "A track plays it.", "Remove macro", "dontAskForTest", "tip", "Keep macro"},
            [this](ConfirmChoice choice, bool) {
                ++answers;
                answer = choice;
            });
        window = dynamic_cast<juce::AlertWindow*>(juce::Component::getCurrentlyModalComponent(0));
        ASSERT_NE(window, nullptr);
        ASSERT_TRUE(keys::takeFocus(*window->getButton(0)));
    }
    void TearDown() override {
        if (window != nullptr)
            window->exitModalState(0);
        synth::test::flushMessageQueue();
    }
    bool ringOn(int index) {
        return synth::test::waitUntil([this, index] { return window->getButton(index)->hasKeyboardFocus(false); });
    }
    void press(const juce::KeyPress& key) { keys::deliver(*window, key); }
    bool answered() {
        return synth::test::waitUntil([this] { return answers > 0; });
    }

    juce::Component::SafePointer<juce::AlertWindow> window;
    int answers = 0;
    std::optional<ConfirmChoice> answer;
};

} // namespace

TEST_F(ConfirmDialogKeys, NoButtonKeepsAWindowWideReturnShortcut) {
    open();
    for (int i = 0; i < window->getNumButtons(); ++i)
        EXPECT_FALSE(window->getButton(i)->isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::returnKey)))
            << window->getButton(i)->getButtonText();
}

TEST_F(ConfirmDialogKeys, LeftAndRightMoveTheRingAndStopAtTheEnds) {
    open();
    press(kRight);
    EXPECT_TRUE(ringOn(1));
    press(kRight);
    EXPECT_TRUE(ringOn(2));
    press(kRight);
    EXPECT_TRUE(ringOn(2));
    press(kLeft);
    press(kLeft);
    press(kLeft);
    EXPECT_TRUE(ringOn(0));
}

TEST_F(ConfirmDialogKeys, ReturnOnTheRingedKeepButtonAnswersKeepAndNothingElse) {
    open();
    press(kRight);
    ASSERT_TRUE(ringOn(1));
    press(keys::kReturn);
    ASSERT_TRUE(answered());
    synth::test::flushMessageQueue();
    EXPECT_EQ(answers, 1);
    EXPECT_EQ(answer, ConfirmChoice::alternate);
}

TEST_F(ConfirmDialogKeys, ReturnOnOpenStillPressesTheDefaultAndEscapeStillCancels) {
    open();
    press(keys::kReturn);
    ASSERT_TRUE(answered());
    EXPECT_EQ(answer, ConfirmChoice::confirm);

    answers = 0;
    open();
    press(keys::kEscape);
    ASSERT_TRUE(answered());
    EXPECT_EQ(answer, ConfirmChoice::cancel);
}

// Every alert goes through PopupMotion::attach, which is where the keys are installed, so the message boxes get the
// same keys as the app's own confirm window. A name prompt's Return still presses its default button from the field.
TEST_F(ConfirmDialogKeys, MessageBoxesAndNamePromptsGetTheSameKeys) {
    synth::theme::AppLookAndFeel lookAndFeel;
    std::unique_ptr<juce::AlertWindow> box(lookAndFeel.createAlertWindow(
        "Delete preset", "Delete it?", "Delete", "Cancel", {}, juce::MessageBoxIconType::WarningIcon, 2, nullptr));
    ASSERT_NE(box, nullptr);
    for (int i = 0; i < box->getNumButtons(); ++i)
        EXPECT_FALSE(box->getButton(i)->isRegisteredForShortcut(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(box->getButton(0)->isRegisteredForShortcut(juce::KeyPress('d', 0, 0))) << "the letter key stays";
    box->setLookAndFeel(nullptr);

    juce::AlertWindow prompt("Rename", "New name:", juce::AlertWindow::NoIcon);
    prompt.addTextEditor("name", "Bass");
    prompt.addButton("Rename", 1, juce::KeyPress(juce::KeyPress::returnKey));
    prompt.addButton("Cancel", 0, juce::KeyPress(juce::KeyPress::escapeKey));
    synth::ui::PopupMotion::attach(prompt);
    int result = -1;
    prompt.enterModalState(true, juce::ModalCallbackFunction::create([&result](int r) { result = r; }), false);
    ASSERT_TRUE(keys::takeFocus(*prompt.getTextEditor("name")));
    keys::deliver(*prompt.getTextEditor("name"), keys::kReturn);
    EXPECT_TRUE(synth::test::waitUntil([&result] { return result == 1; }));
}
