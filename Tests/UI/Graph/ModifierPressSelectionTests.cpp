// ModifierPressSelectionTests.cpp
// A Ctrl/Cmd press on a card, held: nothing changes on the canvas until it either becomes a drag (then the selection
// collapses onto the card) or is released (then the card is toggled). Real mouse events throughout.

#include "../../Macros/MacroContainer/MacroDragTestHelpers.h"
#include <gtest/gtest.h>

namespace {

const juce::ModifierKeys kCtrlClick(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::ctrlModifier);

struct PressRig {
    AudioEngine engine;
    GraphEditor editor{engine};
    NodeID a, b, c;

    PressRig() {
        editor.setSize(1600, 1200);
        a = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 100, 100);
        b = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 600, 100);
        c = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 1100, 100);
    }
    ModuleComponent& card(NodeID id) { return *findComponent(editor, id); }
    static juce::Point<int> pressPos(ModuleComponent& comp) {
        return {comp.getWidth() / 2, ModuleComponent::kHeaderHeight + 10};
    }
    void press(NodeID id, juce::ModifierKeys mods) {
        auto& comp = card(id);
        comp.mouseDown(realMouseEvent(comp, pressPos(comp), pressPos(comp), mods));
    }
    void drag(NodeID id, juce::Point<int> by, juce::ModifierKeys mods) {
        auto& comp = card(id);
        comp.mouseDrag(realMouseEvent(comp, pressPos(comp) + by, pressPos(comp), mods, true));
    }
    void release(NodeID id, juce::Point<int> by, juce::ModifierKeys mods) {
        auto& comp = card(id);
        comp.mouseUp(realMouseEvent(comp, pressPos(comp) + by, pressPos(comp), mods, by != juce::Point<int>()));
    }
    bool selected(std::initializer_list<NodeID> ids) {
        if (editor.getSelectionCount() != (int)ids.size())
            return false;
        for (const auto id : ids)
            if (!editor.isNodeSelected(id))
                return false;
        return true;
    }
};

} // namespace

// Regression test: the press collapsed the selection onto the pressed card until the release.
TEST(ModifierPressSelection, AHeldPressKeepsTheSelectionAndTheReleaseAddsTheCard) {
    for (const auto& mods : {kCmdClick, kCtrlClick}) {
        PressRig rig;
        rig.editor.setSelectedNodes({rig.a, rig.c});
        const auto was = rig.card(rig.b).getPosition();
        rig.press(rig.b, mods);
        EXPECT_TRUE(rig.selected({rig.a, rig.c})) << "at the press";
        for (const auto wobble : {juce::Point<int>(0, 0), juce::Point<int>(1, 0), juce::Point<int>(2, 2)}) {
            rig.drag(rig.b, wobble, mods);
            EXPECT_TRUE(rig.selected({rig.a, rig.c})) << "a finger that trembles is still a click";
            EXPECT_FALSE(rig.editor.getDragDropController().isDragPreviewActive()) << "no grid, no ghost";
        }
        rig.release(rig.b, {2, 2}, mods);
        EXPECT_TRUE(rig.selected({rig.a, rig.b, rig.c}));
        EXPECT_EQ(rig.card(rig.b).getPosition(), was);
    }
}

TEST(ModifierPressSelection, ASelectedCardLeavesTheSelectionOnlyOnRelease) {
    PressRig rig;
    rig.editor.setSelectedNodes({rig.a, rig.b});
    rig.press(rig.b, kCmdClick);
    EXPECT_TRUE(rig.selected({rig.a, rig.b}));
    rig.release(rig.b, {}, kCmdClick);
    EXPECT_TRUE(rig.selected({rig.a}));
}

TEST(ModifierPressSelection, ADragCollapsesOntoTheCardAndMovesOnlyThatOne) {
    for (const auto& mods : {kCmdClick, kCtrlClick}) {
        PressRig rig;
        rig.editor.setSelectedNodes({rig.a, rig.c});
        const auto a = rig.card(rig.a).getPosition(), b = rig.card(rig.b).getPosition(),
                   c = rig.card(rig.c).getPosition();
        rig.press(rig.b, mods);
        rig.drag(rig.b, {0, 60}, mods);
        EXPECT_TRUE(rig.selected({rig.b}));
        EXPECT_TRUE(rig.editor.getDragDropController().isDragPreviewActive());
        EXPECT_FALSE(rig.editor.isSelectionDragActive()) << "never a group drag";
        EXPECT_EQ(rig.card(rig.b).getPosition(), b + juce::Point<int>(0, 60)) << "the grab point stays under the hand";
        rig.release(rig.b, {0, 60}, mods);
        EXPECT_TRUE(rig.selected({rig.b}));
        EXPECT_EQ(rig.card(rig.a).getPosition(), a);
        EXPECT_EQ(rig.card(rig.c).getPosition(), c);
    }
}

TEST(ModifierPressSelection, APressDraggedOutAndBackIsStillTheToggle) {
    PressRig rig;
    rig.editor.setSelectedNodes({rig.a, rig.c});
    rig.press(rig.b, kCmdClick);
    // Events are in the card's own space, and the card follows the hand: back home is minus the way out.
    rig.drag(rig.b, {0, 60}, kCmdClick);
    ASSERT_TRUE(rig.selected({rig.b}));
    rig.drag(rig.b, {0, -60}, kCmdClick);
    rig.release(rig.b, {}, kCmdClick);
    EXPECT_TRUE(rig.selected({rig.a, rig.b, rig.c}));
    EXPECT_FALSE(rig.editor.getDragDropController().isDragPreviewActive());
}

// A Cmd press whose release never came must not turn the next plain drag of a group into a single-card one.
TEST(ModifierPressSelection, APressWithNoReleaseLeavesNothingBehind) {
    PressRig rig;
    rig.editor.setSelectedNodes({rig.a, rig.b});
    rig.press(rig.b, kCmdClick);
    rig.press(rig.b, kPlainClick);
    rig.drag(rig.b, {0, 60}, kPlainClick);
    EXPECT_TRUE(rig.selected({rig.a, rig.b}));
    EXPECT_TRUE(rig.editor.isSelectionDragActive());
    rig.release(rig.b, {0, 60}, kPlainClick);
}

// Nor may a plain press on a group whose release never came collapse what a later Cmd press puts back.
TEST(ModifierPressSelection, APlainPressWithNoReleaseDoesNotCollapseALaterToggle) {
    PressRig rig;
    rig.editor.setSelectedNodes({rig.a, rig.b, rig.c});
    rig.press(rig.b, kPlainClick);
    rig.press(rig.b, kCmdClick);
    rig.drag(rig.b, {0, 60}, kCmdClick);
    rig.drag(rig.b, {0, -60}, kCmdClick);
    rig.release(rig.b, {}, kCmdClick);
    EXPECT_TRUE(rig.selected({rig.a, rig.c}));
}
