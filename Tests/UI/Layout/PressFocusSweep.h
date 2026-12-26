#pragma once

// PressFocusSweep.h -- the press-focus table (docs/development/accessibility.md, "A press moves the keys"): a surface
// that paints its own keyboard cursor lists two items of it here, and pressFocusSweep presses them for real through the
// window's peer. A left press puts the cursor on the item and shows no ring; a right press puts it on the item and
// shows the ring, while the menu is open and after it closes; the next left press hides the ring again.
// The tables: PressFocusSweepTests.cpp (widgets on their own), PressFocusTimelineSweepTests.cpp,
// PointEditing/PointEditorSharedMouseTests.cpp (the curve and morph editors),
// PressFocusAppSweepTests.cpp (the mixer, the library and the toolbars in the app).
#include "NativeWindowTestGuard.h"
#include "PressProbe.h"
#include "RealKeyDelivery.h"
#include "TestMode/TestModeInput.h"
#include "UI/Layout/FocusVisible.h"
#include <functional>
#include <gtest/gtest.h>
#include <string>

namespace synth::test::press_focus {

/** Where a press goes: a point of `target`, in its own coordinates. */
struct Spot {
    juce::Component* target = nullptr;
    juce::Point<int> at;
};

inline Spot centreOf(juce::Component* c) { return c != nullptr ? Spot{c, c->getLocalBounds().getCentre()} : Spot{}; }

struct Surface {
    std::string name;
    std::function<Spot(int item)> spot; // item 0 or 1, asked right before the press (a press may rebuild the surface)
    std::function<int()> cursor;        // the item the keys act on now: 0 or 1, else -1
    // False for a surface that keeps its place on a press without taking keyboard focus: nothing rings there.
    bool takesKeys = true;
};

inline void closeMenus() {
    juce::PopupMenu::dismissAllActiveMenus();
    synth::test::flushMessageQueue();
}

/** One press, held until release(). */
class Press {
public:
    Press(Spot spot, synth::testmode::Button button) {
        step_.target = spot.target;
        step_.local = spot.at;
        step_.button = button;
        target_ = spot.target;
        juce::String error;
        synth::testmode::sendMouse(step_, error);
        step_.buttonDown = true;
        sent_ = synth::testmode::sendMouse(step_, error);
        EXPECT_TRUE(sent_) << error;
        synth::test::flushMessageQueue();
    }
    ~Press() { release(); }
    Press(const Press&) = delete;
    Press& operator=(const Press&) = delete;

    /** Closes what the press opened, then lets go. */
    void release() {
        if (!sent_)
            return;
        sent_ = false;
        closeMenus();
        step_.buttonDown = false;
        juce::String error;
        if (target_ != nullptr)
            synth::testmode::sendMouse(step_, error);
        synth::test::flushMessageQueue();
        closeMenus(); // a button's own click may open its menu on release
    }

private:
    synth::testmode::MouseStep step_;
    juce::Component::SafePointer<juce::Component> target_;
    bool sent_ = false;
};

inline void leftClick(Spot spot) { Press(spot, synth::testmode::Button::left).release(); }

/** The rule on one surface. `helper` holds the keys before the first press. */
inline void pressFocusSweep(const Surface& s, juce::Component& helper) {
    SCOPED_TRACE(s.name);
    const synth::test::IgnoreWindowOrder ignoreWindowOrder;
    if (!synth::test::real_keys::takeFocus(helper))
        GTEST_SKIP() << "this machine would not give a temporary window the keyboard";
    synth::test::flushMessageQueue();
    synth::ui::resetFocusVisibleForTest();
    const auto spot = [&s](int item) {
        const auto at = s.spot(item);
        EXPECT_NE(at.target, nullptr) << "item " << item << " is not on screen";
        return at;
    };

    auto at = spot(0);
    ASSERT_NE(at.target, nullptr);
    leftClick(at);
    EXPECT_EQ(s.cursor(), 0) << "a left press moves the cursor to the pressed item";
    EXPECT_FALSE(synth::ui::focusMarksShown()) << "a left press shows no ring";
    if (s.takesKeys)
        EXPECT_FALSE(helper.hasKeyboardFocus(true)) << "a left press takes the keys";

    at = spot(1);
    ASSERT_NE(at.target, nullptr);
    {
        Press right(at, synth::testmode::Button::right);
        EXPECT_EQ(s.cursor(), 1) << "a right press moves the cursor to the pressed item, before its menu";
        EXPECT_EQ(synth::ui::focusMarksShown(), s.takesKeys) << "the ring while the menu is open";
    }
    EXPECT_EQ(s.cursor(), 1) << "and it stays there once the menu is gone";
    EXPECT_EQ(synth::ui::focusMarksShown(), s.takesKeys) << "the ring after the menu";

    at = spot(1);
    ASSERT_NE(at.target, nullptr);
    leftClick(at);
    EXPECT_EQ(s.cursor(), 1);
    EXPECT_FALSE(synth::ui::focusMarksShown()) << "the next left press hides the ring";
}

/** A window on the desktop with a stop that holds the keys first; the surface under test sits below that stop. */
class PressFocusWindow : public ::testing::Test {
protected:
    void SetUp() override {
        if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            GTEST_SKIP() << "needs a display";
        if (nativeWindowsAbortHere())
            GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
        synth::ui::installFocusVisible();
        window_.setSize(1300, 760);
        helper_.setWantsKeyboardFocus(true);
        window_.addAndMakeVisible(helper_);
        helper_.setBounds(0, 0, 60, 16);
        window_.addToDesktop(juce::ComponentPeer::windowIsTemporary);
        window_.setVisible(true);
    }
    void TearDown() override {
        closeMenus();
        window_.removeAllChildren();
        window_.removeFromDesktop();
    }
    /** Shows `c` in the window at its own size. */
    void show(juce::Component& c) {
        window_.addAndMakeVisible(c);
        c.setTopLeftPosition(0, 20);
        synth::test::flushMessageQueue();
    }
    void sweep(const Surface& s) { pressFocusSweep(s, helper_); }

    juce::Component window_;
    juce::Component helper_;
};

} // namespace synth::test::press_focus
