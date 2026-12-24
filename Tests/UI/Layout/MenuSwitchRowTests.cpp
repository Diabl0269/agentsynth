// MenuSwitchRowTests.cpp: a pop-up menu row with a switch, in a real menu window, driven by real key and mouse events
// through the window's peer: the arrows reach every row (off ones and the native ones), Space flips and the menu stays
// open, Return picks only a pickable row, and a click on the switch never closes the menu.
#include "../../TestMode/TestModeRig.h"
#include "../../TestWait.h"
#include "TestMode/TestModeInput.h"
#include "UI/Layout/MenuSwitchRow.h"
#include "UI/Layout/PointerState.h"
#include <algorithm>
#include <map>

using synth::ui::MenuSwitch;
using synth::ui::MenuSwitchRow;
using synth::ui::MenuSwitchState;
using namespace synth::testmode;

namespace {

struct Model {
    bool on = false;
    bool available = true;
    bool canFlip = true;
    int flips = 0;
};

MenuSwitch switchFor(Model& m) {
    MenuSwitch control;
    control.read = [&m] { return MenuSwitchState{m.available, m.on, m.canFlip, m.on}; };
    control.flip = [&m](bool on) {
        ++m.flips;
        m.on = on;
    };
    control.tooltip = "Turn it on or off";
    control.blockedTip = "It stays on";
    return control;
}

std::vector<juce::Component*> topLevels() {
    std::vector<juce::Component*> all;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        all.push_back(desktop.getComponent(i));
    return all;
}

// "No input" (native), an off row, an on row, a submenu and a last native row, shown for real.
struct OpenMenu {
    Model off, on;
    int result = -1;
    juce::Component::SafePointer<juce::Component> window;

    // Test mode runs with the window-order check off; the same here, or a window of another app takes the pointer.
    const bool previousIgnoreOrder = juce::ComponentPeer::ignoreWindowOrderForHitTests;

    OpenMenu() {
        juce::ComponentPeer::ignoreWindowOrderForHitTests = true;
        on.on = true;
        synth::ui::usePopupMenuSyntheticPointer(true);
    }
    ~OpenMenu() {
        juce::PopupMenu::dismissAllActiveMenus();
        testmode_rig::pump(50);
        synth::ui::usePopupMenuSyntheticPointer(false);
        synth::ui::clearSyntheticPointer();
        juce::ComponentPeer::ignoreWindowOrderForHitTests = previousIgnoreOrder;
    }

    bool open() {
        if (nativeWindowsAbortHere() || juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
            return false;
        juce::PopupMenu menu, sub;
        sub.addItem(40, "A track");
        menu.addItem(1, "No input");
        synth::ui::addMenuSwitchRow(menu, 10, "In 1", false, switchFor(off));
        synth::ui::addMenuSwitchRow(menu, 11, "In 2", true, switchFor(on));
        menu.addSubMenu("Another track", sub);
        menu.addItem(3, "Audio settings...");
        const auto before = topLevels();
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({200, 200, 1, 1}),
                           [this](int r) { result = r; });
        synth::test::waitUntil(
            [&] {
                for (auto* c : topLevels())
                    if (std::find(before.begin(), before.end(), c) == before.end() && !rows(*c).empty())
                        window = c;
                return window != nullptr;
            },
            2000);
        testmode_rig::pump(100);
        return window != nullptr;
    }

    static std::vector<MenuSwitchRow*> rows(juce::Component& w) {
        std::vector<MenuSwitchRow*> found;
        for (auto* item : w.getChildren())
            for (auto* child : item->getChildren())
                if (auto* row = dynamic_cast<MenuSwitchRow*>(child))
                    found.push_back(row);
        return found;
    }
    MenuSwitchRow& row(int index) { return *rows(*window)[(std::size_t)index]; }

    void key(int code) {
        ASSERT_NE(window, nullptr);
        window->getPeer()->handleKeyPress(juce::KeyPress(code));
        testmode_rig::pump(20);
    }
    void down() { key(juce::KeyPress::downKey); }
    void space() { key(juce::KeyPress::spaceKey); }
    void enter() { key(juce::KeyPress::returnKey); }

    bool stillOpen() {
        testmode_rig::pump(100);
        return window != nullptr && window->isVisible() && result == -1;
    }

    void click(juce::Component& target) {
        juce::String error;
        const juce::Point<int> centre = target.getLocalBounds().getCentre();
        ASSERT_TRUE(sendMouse({&target, centre, juce::ModifierKeys(), false, Button::left}, error)) << error;
        ASSERT_TRUE(sendMouse({&target, centre, juce::ModifierKeys(), true, Button::left}, error)) << error;
        ASSERT_TRUE(sendMouse({&target, centre, juce::ModifierKeys(), false, Button::left}, error)) << error;
    }
};

#define OPEN_OR_SKIP(menu)                                                                                             \
    if (!(menu).open())                                                                                                \
    GTEST_SKIP() << "no native menu window in this environment"

} // namespace

TEST(MenuSwitchRow, ArrowsReachTheOffRowSpaceFlipsItAndTheMenuStaysOpen) {
    OpenMenu menu;
    OPEN_OR_SKIP(menu);
    menu.down(); // No input
    menu.down(); // the off row
    ASSERT_TRUE(menu.row(0).isItemHighlighted());
    EXPECT_EQ(menu.row(0).accessibleName(), "In 1, off");

    menu.enter();
    EXPECT_TRUE(menu.stillOpen()) << "Return on an off row picks nothing";

    menu.space();
    EXPECT_EQ(menu.off.flips, 1);
    EXPECT_TRUE(menu.off.on);
    EXPECT_TRUE(menu.stillOpen());
    EXPECT_EQ(menu.row(0).accessibleName(), "In 1, on");

    menu.down();
    ASSERT_TRUE(menu.row(1).isItemHighlighted());
    EXPECT_EQ(menu.row(1).accessibleName(), "In 2, on, selected");
    EXPECT_FALSE(menu.row(0).isItemHighlighted());
}

TEST(MenuSwitchRow, ReturnPicksAnOnRow) {
    OpenMenu menu;
    OPEN_OR_SKIP(menu);
    menu.down();
    menu.down();
    menu.down(); // the on row
    menu.enter();
    synth::test::waitUntil([&] { return menu.result != -1; }, 2000);
    EXPECT_EQ(menu.result, 11);
}

TEST(MenuSwitchRow, TheArrowsStillReachTheNativeRowsBothWays) {
    OpenMenu menu;
    OPEN_OR_SKIP(menu);
    menu.key(juce::KeyPress::upKey); // from nothing: the last row
    menu.enter();
    synth::test::waitUntil([&] { return menu.result != -1; }, 2000);
    EXPECT_EQ(menu.result, 3) << "Audio settings";
}

TEST(MenuSwitchRow, DownWalksFromTheSwitchRowsToTheSubmenuAndOnAndWraps) {
    OpenMenu menu;
    OPEN_OR_SKIP(menu);
    for (int i = 0; i < 6; ++i) // No input, In 1, In 2, Another track, Audio settings, No input again
        menu.down();
    menu.enter();
    synth::test::waitUntil([&] { return menu.result != -1; }, 2000);
    EXPECT_EQ(menu.result, 1);
}

TEST(MenuSwitchRow, AClickOnTheSwitchFlipsAndLeavesTheMenuOpen) {
    OpenMenu menu;
    OPEN_OR_SKIP(menu);
    menu.click(menu.row(0).getSwitchForTest());
    EXPECT_EQ(menu.off.flips, 1);
    EXPECT_TRUE(menu.stillOpen());
    menu.click(menu.row(0).getSwitchForTest());
    EXPECT_FALSE(menu.off.on);
    EXPECT_TRUE(menu.stillOpen());
}

TEST(MenuSwitchRow, ABlockedOrGoneSwitchDoesNothing) {
    OpenMenu menu;
    OPEN_OR_SKIP(menu);
    menu.on.canFlip = false;
    menu.row(1).refresh();
    EXPECT_EQ(menu.row(1).switchTooltip(), "It stays on");
    menu.click(menu.row(1).getSwitchForTest());
    EXPECT_EQ(menu.on.flips, 0);
    menu.off.available = false; // unplugged while the menu is open
    menu.click(menu.row(0).getSwitchForTest());
    EXPECT_EQ(menu.off.flips, 0);
    EXPECT_TRUE(menu.stillOpen());
}

TEST(MenuSwitchRow, TheKeysHoldTheTipBackUntilThePointerMoves) {
    OpenMenu menu;
    OPEN_OR_SKIP(menu);
    const juce::Point<int> rest{600, 500};
    synth::ui::setSyntheticPointer(rest);
    EXPECT_FALSE(synth::ui::areMenuTipsQuietForTest(*menu.window));

    for (const int code : {juce::KeyPress::downKey, juce::KeyPress::upKey}) {
        menu.key(code);
        EXPECT_TRUE(synth::ui::areMenuTipsQuietForTest(*menu.window));
        synth::ui::setSyntheticPointer(rest.translated(code == juce::KeyPress::downKey ? 3 : 6, 0));
        EXPECT_FALSE(synth::ui::areMenuTipsQuietForTest(*menu.window)) << "the pointer moved";
        synth::ui::setSyntheticPointer(rest);
    }

    menu.down(); // onto a switch row
    menu.down();
    synth::ui::setSyntheticPointer(rest.translated(9, 0));
    ASSERT_FALSE(synth::ui::areMenuTipsQuietForTest(*menu.window));
    menu.space();
    EXPECT_TRUE(synth::ui::areMenuTipsQuietForTest(*menu.window));
}
