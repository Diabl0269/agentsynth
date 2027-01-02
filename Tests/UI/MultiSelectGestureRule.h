// MultiSelectGestureRule.h -- the one multi-select rule as tests (docs/layout/selection.md#one-rule-for-every-editor):
// where a plain drag is free it draws a box and Shift or Cmd adds; where a plain drag already pans or paints (module
// canvas, controller surface, drum grid) Cmd draws the box, Cmd+Shift adds, and neither a plain drag nor a Shift drag
// boxes. Cmd-click picks or drops one item everywhere. A new selectable editor writes an adapter and instantiates
// MultiSelectGesture with it, in MultiSelectGestureTests.cpp unless its headers are already widely included.
#pragma once

#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace multi_select_gesture_tests {

constexpr int kShift = juce::ModifierKeys::shiftModifier;
constexpr int kCmd = juce::ModifierKeys::commandModifier;

inline juce::MouseEvent gestureEvent(juce::Component& comp, juce::Point<float> at, juce::Point<float> down, int mods,
                                     bool dragged) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at,
                            juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier | mods), 0.0f, 0.0f, 0.0f, 0.0f,
                            0.0f, &comp, &comp, juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1,
                            dragged);
}

inline void clickAt(juce::Component& comp, juce::Point<float> at, int mods) {
    comp.mouseDown(gestureEvent(comp, at, at, mods, false));
    comp.mouseUp(gestureEvent(comp, at, at, mods, false));
}

inline void dragOn(juce::Component& comp, juce::Point<float> from, juce::Point<float> to, int mods) {
    comp.mouseDown(gestureEvent(comp, from, from, mods, false));
    comp.mouseDrag(gestureEvent(comp, from + (to - from) * 0.5f, from, mods, true));
    comp.mouseDrag(gestureEvent(comp, to, from, mods, true));
    comp.mouseUp(gestureEvent(comp, to, from, mods, true));
}

template <typename Editor>
class MultiSelectGesture : public ::testing::Test {
protected:
    Editor editor;

    static int boxMods() { return Editor::kPlainDragIsTaken ? kCmd : 0; }
    static std::vector<int> addMods() {
        return Editor::kPlainDragIsTaken ? std::vector<int>{kCmd | kShift} : std::vector<int>{kShift, kCmd};
    }
    void box(int first, int last, int mods) {
        dragOn(editor.surface(), editor.boxFrom(first), editor.boxTo(last), mods);
    }
    std::vector<bool> picked() { return {editor.selected(0), editor.selected(1), editor.selected(2)}; }
};

TYPED_TEST_SUITE_P(MultiSelectGesture);

TYPED_TEST_P(MultiSelectGesture, TheBoxGestureSelectsWhatItCoversAndReplaces) {
    this->editor.click(2, 0);
    ASSERT_TRUE(this->editor.selected(2));

    this->box(0, 1, this->boxMods());
    EXPECT_EQ(this->picked(), (std::vector<bool>{true, true, false}));
}

TYPED_TEST_P(MultiSelectGesture, TheAddingGestureGrowsTheSelection) {
    for (const int mods : this->addMods()) {
        this->box(0, 0, this->boxMods()); // back to the first item alone
        ASSERT_EQ(this->picked(), (std::vector<bool>{true, false, false})) << "mods " << mods;

        this->box(1, 2, mods);
        EXPECT_EQ(this->picked(), (std::vector<bool>{true, true, true})) << "mods " << mods;
    }
}

TYPED_TEST_P(MultiSelectGesture, CmdClickPicksAndDropsOneItem) {
    this->editor.click(0, 0);
    this->editor.click(1, kCmd);
    EXPECT_EQ(this->picked(), (std::vector<bool>{true, true, false}));
    this->editor.click(1, kCmd);
    EXPECT_EQ(this->picked(), (std::vector<bool>{true, false, false}));
}

TYPED_TEST_P(MultiSelectGesture, WherePlainDragIsTakenNeitherItNorShiftDragDrawsABox) {
    if constexpr (TypeParam::kPlainDragIsTaken) {
        for (const int mods : {kShift, 0}) {
            this->box(0, 2, mods);
            EXPECT_EQ(this->picked(), (std::vector<bool>{false, false, false})) << "mods " << mods;
        }
    } else {
        GTEST_SKIP() << "a plain drag draws the box here";
    }
}

REGISTER_TYPED_TEST_SUITE_P(MultiSelectGesture, TheBoxGestureSelectsWhatItCoversAndReplaces,
                            TheAddingGestureGrowsTheSelection, CmdClickPicksAndDropsOneItem,
                            WherePlainDragIsTakenNeitherItNorShiftDragDrawsABox);

} // namespace multi_select_gesture_tests
