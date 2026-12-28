// PopupMenuChooseTests.cpp -- bug kind popup-own-path: a menu left by CHOOSING a row must fade out once, in place, like
// every other close. JUCE deletes the chosen menu's window without hiding it, runs the choice, and only then lets
// posted work run, so a picture opened by a posted message left a gap: menu, nothing, menu again, fade. The gap is
// inside the choice's own callbacks, where a test that samples between message pumps cannot see it, so these tests read
// the screen from there. docs/layout/animation.md#popup-windows.
#include "../../TestWait.h"
#include "NativeWindowTestGuard.h"
#include "PopupAlphaTrace.h"
#include "TestMode/TestModeInput.h"
#include "UI/Layout/PointerState.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <functional>
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

using synth::test::flushMessageQueue;
using synth::test::waitUntil;
using synth::ui::PopupMotion;

namespace {

juce::KeyPress key(int code) { return juce::KeyPress(code, juce::ModifierKeys(), 0); }

juce::Component* frontMenu() { return juce::ModalComponentManager::getInstance()->getModalComponent(0); }

// The strongest leaving picture on screen, 0 with none.
float ghostAlpha() {
    float alpha = 0.0f;
    for (auto* ghost : PopupMotion::getLeavingGhostsForTest())
        if (ghost->isVisible())
            alpha = std::max(alpha, ghost->getAlpha());
    return alpha;
}

class PopupMenuChoose : public NeedsDisplayTest {
protected:
    void SetUp() override {
        NeedsDisplayTest::SetUp();
        if (IsSkipped())
            return;
        flushMessageQueue();
        previousLaf = &juce::LookAndFeel::getDefaultLookAndFeel();
        juce::LookAndFeel::setDefaultLookAndFeel(&laf);
        synth::ui::usePopupMenuSyntheticPointer(true); // the real cursor must not move the lit row
        synth::ui::clearSyntheticPointer();
        synth::ui::setReducedMotionForTest(false);
        app.setBounds(100, 100, 400, 300);
        app.addToDesktop(0);
        app.setVisible(true);
    }
    void TearDown() override {
        if (previousLaf == nullptr)
            return;
        juce::PopupMenu::dismissAllActiveMenus();
        flushMessageQueue();
        waitUntil([] { return PopupMotion::getNumLeavingGhosts() == 0; }, 3000);
        synth::ui::setReducedMotionForTest(std::nullopt);
        synth::ui::usePopupMenuSyntheticPointer(false);
        synth::ui::clearSyntheticPointer();
        juce::LookAndFeel::setDefaultLookAndFeel(previousLaf);
    }

    // Opens `menu` and waits until it has finished fading in.
    juce::Component* open(juce::PopupMenu& menu) {
        chosen = -1;
        ghostsAtChoice = -1;
        trace.clear();
        menu.showMenuAsync(juce::PopupMenu::Options().withTargetScreenArea({150, 150, 60, 20}), [this](int result) {
            chosen = result;
            ghostsAtChoice = PopupMotion::getNumLeavingGhosts();
            trace.push_back(ghostAlpha());
        });
        auto* window = frontMenu();
        if (window != nullptr)
            waitUntil([&] { return window->getAlpha() >= 0.999f; }, 3000);
        return window;
    }

    // Reads the rest of the fade into `trace` and checks the whole of it is one fall from full opacity.
    void expectOneFall() {
        ASSERT_FALSE(trace.empty());
        for (const float alpha : trace)
            EXPECT_GT(alpha, 0.0f) << "the menu was gone while its choice ran";
        waitUntil(
            [&] {
                trace.push_back(ghostAlpha());
                return PopupMotion::getNumLeavingGhosts() == 0;
            },
            3000, 1);
        EXPECT_EQ(trace.back(), 0.0f);
        EXPECT_TRUE(synth::test::isUnimodal(trace)) << "it came back after it had begun to leave";
    }

    // Members, not locals of a test: a failed assertion returns early and TearDown then dismisses the menu, which still
    // runs the choice's callback.
    std::vector<float> trace;
    int chosen = -1;
    int ghostsAtChoice = -1;

    synth::theme::AppLookAndFeel laf;
    juce::LookAndFeel* previousLaf = nullptr;
    juce::Component app;
};

juce::PopupMenu threeRows() {
    juce::PopupMenu menu;
    for (int id = 1; id <= 3; ++id)
        menu.addItem(id, "Row " + juce::String(id));
    return menu;
}

} // namespace

TEST_F(PopupMenuChoose, AMenuIsStillOnScreenWhileItsChoiceRunsAndFadesOnce) {
    for (const bool byPointer : {false, true}) {
        SCOPED_TRACE(byPointer ? "pointer" : "keyboard");
        auto menu = threeRows();
        auto* window = open(menu);
        ASSERT_NE(window, nullptr);
        if (byPointer) {
            // A menu reads the pointer on its own timer; its rows take no synthetic press, and a real one ends in the
            // same dismissMenu(item) as Return.
            auto* row = window->getChildComponent(0);
            ASSERT_NE(row, nullptr);
            synth::ui::setSyntheticPointer(row->getScreenBounds().getCentre());
            juce::String error;
            ASSERT_TRUE(synth::testmode::sendMouse(
                {row, row->getLocalBounds().getCentre(), juce::ModifierKeys(), false, synth::testmode::Button::left},
                error))
                << error;
        } else {
            window->keyPressed(key(juce::KeyPress::downKey));
        }
        // Return does nothing until a row is lit, which the menu's timer does for the pointer.
        juce::Component::SafePointer<juce::Component> safe(window);
        const auto choose = [&] {
            if (chosen == -1 && safe != nullptr && safe->isCurrentlyModal())
                safe->keyPressed(key(juce::KeyPress::returnKey));
            return chosen != -1;
        };
        ASSERT_TRUE(waitUntil(choose, 5000));
        EXPECT_EQ(chosen, 1);
        EXPECT_EQ(ghostsAtChoice, 1);
        expectOneFall();
    }
}

TEST_F(PopupMenuChoose, AMenuIsStillOnScreenWhileARowsOwnActionRuns) {
    juce::PopupMenu menu;
    menu.addItem("Act", [&] { trace.push_back(ghostAlpha()); });
    auto* window = open(menu);
    ASSERT_NE(window, nullptr);
    window->keyPressed(key(juce::KeyPress::downKey));
    window->keyPressed(key(juce::KeyPress::returnKey));
    // The menu's result comes first, then the row's action.
    ASSERT_TRUE(waitUntil([&] { return trace.size() == 2; }, 3000));
    expectOneFall();
}

TEST_F(PopupMenuChoose, AComboBoxListIsStillOnScreenWhileItsChangeRuns) {
    juce::ComboBox box;
    box.addItemList({"Off", "Bend", "Sync"}, 1);
    box.setSelectedId(1, juce::dontSendNotification);
    app.addAndMakeVisible(box);
    box.setBounds(20, 20, 120, 24);
    box.onChange = [&] { trace.push_back(ghostAlpha()); };
    box.showPopup();
    ASSERT_TRUE(waitUntil([] { return frontMenu() != nullptr; }, 3000));
    auto* window = frontMenu();
    ASSERT_TRUE(waitUntil([&] { return window->getAlpha() >= 0.999f; }, 3000));
    window->keyPressed(key(juce::KeyPress::downKey));
    window->keyPressed(key(juce::KeyPress::returnKey));
    ASSERT_TRUE(waitUntil([&] { return !trace.empty(); }, 3000));
    EXPECT_EQ(box.getSelectedId(), 2);
    expectOneFall();
}

TEST_F(PopupMenuChoose, ReduceMotionAlsoKeepsTheMenuAndAnimationsOffLeavesNoPicture) {
    struct ModeGuard {
        ~ModeGuard() { synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem); }
    } guard;
    for (const bool off : {false, true}) {
        SCOPED_TRACE(off ? "off" : "reduce motion");
        synth::ui::setReducedMotionForTest(true);
        if (off) {
            synth::ui::setReducedMotionForTest(std::nullopt);
            synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
        }
        auto menu = threeRows();
        auto* window = open(menu);
        ASSERT_NE(window, nullptr);
        window->keyPressed(key(juce::KeyPress::downKey));
        window->keyPressed(key(juce::KeyPress::returnKey));
        ASSERT_TRUE(waitUntil([&] { return chosen != -1; }, 3000));
        EXPECT_EQ(ghostsAtChoice, off ? 0 : 1);
        waitUntil([] { return PopupMotion::getNumLeavingGhosts() == 0; }, 3000);
    }
}

// A submenu is deleted with no hide and no callback, whichever way the menu closes.
TEST_F(PopupMenuChoose, ASubmenuLeavesOnAPictureOfItselfWithItsRowLit) {
    for (const bool choose : {true, false}) {
        SCOPED_TRACE(choose ? "choose" : "escape");
        juce::PopupMenu sub = threeRows(), menu;
        menu.addSubMenu("More", sub);
        auto* root = open(menu);
        ASSERT_NE(root, nullptr);
        root->keyPressed(key(juce::KeyPress::downKey));
        root->keyPressed(key(juce::KeyPress::rightKey));
        juce::Component::SafePointer<juce::Component> submenu(frontMenu());
        ASSERT_NE(submenu.getComponent(), root);
        ASSERT_TRUE(waitUntil([&] { return submenu->getAlpha() >= 0.999f; }, 3000));
        submenu->keyPressed(key(juce::KeyPress::downKey)); // the lit row is no longer the one it opened with
        flushMessageQueue();
        const auto bounds = submenu->getScreenBounds();
        const auto rowSpot = [&](int row) {
            const auto r = submenu->getChildComponent(row)->getBounds();
            return juce::Point<int>(r.getRight() - 12, r.getCentreY());
        };
        const auto lit = rowSpot(1), unlit = rowSpot(0);
        const auto live = submenu->createComponentSnapshot(submenu->getLocalBounds());
        ASSERT_NE(live.getPixelAt(lit.x, lit.y), live.getPixelAt(unlit.x, unlit.y)) << "the test reads the lit row";

        submenu->keyPressed(key(choose ? juce::KeyPress::returnKey : juce::KeyPress::escapeKey));
        EXPECT_EQ(submenu.getComponent(), nullptr);
        const auto pictureOfSubmenu = [&]() -> juce::Component* {
            for (auto* ghost : PopupMotion::getLeavingGhostsForTest())
                if (ghost->getBounds().getCentre().getDistanceFrom(bounds.getCentre()) < 6)
                    return ghost;
            return nullptr;
        };
#if !JUCE_MAC
        waitUntil([&] { return pictureOfSubmenu() != nullptr; }, 3000, 1);
#endif
        auto* ghost = pictureOfSubmenu();
        ASSERT_NE(ghost, nullptr) << "the submenu vanished before its picture was up";
        const auto left = ghost->createComponentSnapshot(ghost->getLocalBounds());
        const auto a = left.getPixelAt(lit.x, lit.y), b = live.getPixelAt(lit.x, lit.y);
        EXPECT_NEAR(a.getRed(), b.getRed(), 6);
        EXPECT_NEAR(a.getGreen(), b.getGreen(), 6);
        EXPECT_NEAR(a.getBlue(), b.getBlue(), 6);

        ASSERT_TRUE(waitUntil([&] { return chosen != -1; }, 3000));
        EXPECT_EQ(chosen, choose ? 2 : 0);
        EXPECT_LE(PopupMotion::getNumLeavingGhosts(), 2) << "one picture for each window";
        waitUntil([] { return PopupMotion::getNumLeavingGhosts() == 0; }, 3000);
    }
}
