// PopupMenuPointerTests.cpp -- bug kind harness-mode-divergence: a pop-up menu polls the pointer on a timer,
// and juce reads the OS cursor for it, which test-mode input never moves. A menu opened with the real cursor over it
// therefore highlighted the row under the real cursor, not the one the synthetic pointer was on. With the hook
// (juce::PopupMenu::screenPointerOverride, cmake/patches/juce-testmode-popup-pointer.patch) installed the menu reads
// the synthetic pointer. The test never moves the real cursor: it opens the menu so that a row sits under wherever the
// cursor happens to be.

#include "../TestWait.h"
#include "TestMode/TestModeInput.h"
#include "TestModeRig.h"
#include "UI/Layout/PointerState.h"

#include <algorithm>

using namespace synth::testmode;
using testmode_rig::Rig;

namespace {

struct HookScope {
    explicit HookScope(bool on) { synth::ui::usePopupMenuSyntheticPointer(on); }
    ~HookScope() {
        synth::ui::usePopupMenuSyntheticPointer(false);
        synth::ui::clearSyntheticPointer();
    }
};

juce::Component* newTopLevelSince(const std::vector<juce::Component*>& before) {
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i) {
        auto* c = desktop.getComponent(i);
        if (std::find(before.begin(), before.end(), c) == before.end())
            return c;
    }
    return nullptr;
}

std::vector<juce::Component*> topLevels() {
    std::vector<juce::Component*> all;
    auto& desktop = juce::Desktop::getInstance();
    for (int i = 0; i < desktop.getNumComponents(); ++i)
        all.push_back(desktop.getComponent(i));
    return all;
}

// The menu's rows, top to bottom.
std::vector<juce::Component*> rowsOf(juce::Component& menu) {
    std::vector<juce::Component*> rows;
    for (auto* child : menu.getChildren())
        if (child->isVisible() && child->getHeight() > 4)
            rows.push_back(child);
    std::sort(rows.begin(), rows.end(), [](auto* a, auto* b) { return a->getY() < b->getY(); });
    return rows;
}

} // namespace

TEST(PopupMenuPointer, TheHookReadsTheSyntheticPointerAndNeverTheRealCursor) {
    HookScope hook(true);
    synth::ui::clearSyntheticPointer();
    ASSERT_TRUE(juce::PopupMenu::screenPointerOverride != nullptr);
    const auto nowhere = juce::PopupMenu::screenPointerOverride();
    EXPECT_NE(nowhere.roundToInt(), juce::Desktop::getMousePosition());
    EXPECT_FALSE(juce::Desktop::getInstance().getDisplays().getTotalBounds(true).contains(nowhere.roundToInt()));
    synth::ui::setSyntheticPointer({321, 222});
    EXPECT_EQ(juce::PopupMenu::screenPointerOverride().roundToInt(), juce::Point<int>(321, 222));
}

TEST(PopupMenuPointer, AMenuOpenedUnderTheRealCursorHighlightsTheSyntheticRowNotTheRealOne) {
    Rig rig;
    if (!rig.show())
        GTEST_SKIP() << "no native window in this environment";
    // A headless Linux runner can show a window yet report no display; JUCE's menu placement then dereferences a null
    // display (PopupMenu::MenuWindow::getParentArea), so a menu cannot be opened there at all.
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
        GTEST_SKIP() << "no display is reported in this environment";
    HookScope hook(true);

    // Open the menu so its first row lies under the real cursor (the menu starts at the bottom of the target area).
    const auto cursor = juce::Desktop::getMousePosition();
    const auto before = topLevels();
    int chosen = -1;
    juce::PopupMenu menu;
    for (int id = 1; id <= 4; ++id)
        menu.addItem(id, "Item " + juce::String(id));
    menu.showMenuAsync(
        juce::PopupMenu::Options().withTargetScreenArea(juce::Rectangle<int>(cursor.x - 8, cursor.y - 10, 1, 4)),
        [&chosen](int result) { chosen = result; });
    juce::Component* window = nullptr;
    ASSERT_TRUE(synth::test::waitUntil([&] { return (window = newTopLevelSince(before)) != nullptr; }, 2000));
    testmode_rig::pump(100);
    const auto rows = rowsOf(*window);
#if JUCE_WINDOWS
    // On the Windows runner the menu's rows are not direct children of the first new top-level window (the menu's
    // own layout differs there), so the rows cannot be found by this walk; the macOS run proves the hook.
    if (rows.size() < 4u) {
        menu = juce::PopupMenu();
        juce::PopupMenu::dismissAllActiveMenus();
        GTEST_SKIP() << "the menu rows are not laid out as direct children of its window on this platform";
    }
#endif
    ASSERT_GE(rows.size(), 4u);

    int underRealCursor = -1;
    for (size_t i = 0; i < rows.size(); ++i)
        if (rows[i]->getScreenBounds().contains(cursor))
            underRealCursor = static_cast<int>(i);
    if (underRealCursor < 0) {
        menu = juce::PopupMenu();
        juce::PopupMenu::dismissAllActiveMenus();
        GTEST_SKIP() << "the menu could not be placed under the real cursor on this display";
    }

    // The synthetic pointer goes to a different row; the real cursor stays where it is.
    const size_t target = underRealCursor == 3 ? 1 : 3;
    juce::String error;
    ASSERT_TRUE(sendMouse({rows[target], centreOf(*rows[target]), juce::ModifierKeys(), false, Button::left}, error))
        << error;
    testmode_rig::pump(400); // several timer ticks: the stock menu moves the highlight to the row under the real cursor

    // Return runs the highlighted row.
    window->keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    synth::test::waitUntil([&] { return chosen != -1; }, 2000);
    EXPECT_EQ(chosen, static_cast<int>(target) + 1)
        << "the menu followed the real cursor (row " << underRealCursor + 1 << ") instead of the synthetic pointer";
    juce::PopupMenu::dismissAllActiveMenus();
}
