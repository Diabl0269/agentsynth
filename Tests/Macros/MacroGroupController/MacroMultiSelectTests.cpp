// MacroMultiSelectTests.cpp
//
// Shift-click and Cmd-drag select several macros at once, so Fold and Pack Macros and Expand act on all of them.
// Driven through the real mouse handlers: a folded card's own mouseDown, the canvas's mouseDown/Drag/Up for an open
// macro's name chip and for a marquee.

#include "../MacroContainer/MacroContainerTestHelpers.h"

#include "Modules/OscillatorModule.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include <gtest/gtest.h>

namespace {

juce::MouseEvent shiftMouse(juce::Component& comp, juce::Point<int> pos, bool dragged, bool shift = true,
                            bool cmd = false) {
    auto mods = juce::ModifierKeys(juce::ModifierKeys::leftButtonModifier);
    if (shift)
        mods = mods.withFlags(juce::ModifierKeys::shiftModifier);
    if (cmd)
        mods = mods.withFlags(juce::ModifierKeys::commandModifier);
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos.toFloat(), mods, 0.0f, 0.0f, 0.0f,
                            0.0f, 0.0f, &comp, &comp, juce::Time::getCurrentTime(), pos.toFloat(),
                            juce::Time::getCurrentTime(), 1, dragged);
}

struct Patch {
    AudioEngine engine;
    GraphEditor editor{engine, nullptr};

    Patch() { editor.setSize(1600, 1200); }

    NodeID osc(int x, int y) { return addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), x, y); }
    juce::String macroAt(int x, int y, bool collapsed) {
        editor.setSelectedNodes({osc(x, y), osc(x + 300, y)});
        const auto id = editor.getMacroController().groupSelectionIntoMacro();
        editor.getMacroController().setMacroCollapsed(id, collapsed);
        editor.updateComponents();
        editor.clearSelection();
        return id;
    }
    bool collapsed(const juce::String& id) { return editor.getMacros().find(id)->collapsed; }
    MacroCardComponent& card(const juce::String& id) { return *editor.getMacroController().getMacroCardForTest(id); }
    void shiftClickCard(const juce::String& id) {
        auto& c = card(id);
        const juce::Point<int> p(c.getWidth() / 2, c.getHeight() / 2);
        c.mouseDown(shiftMouse(c, p, false));
        c.mouseUp(shiftMouse(c, p, false));
    }
    juce::Point<int> chipPoint(const juce::String& id) {
        return editor.getMacroController().macroChipBounds(id).getCentre();
    }
    void shiftClickChip(const juce::String& id) {
        const auto p = chipPoint(id);
        editor.mouseDown(shiftMouse(editor, p, false));
        editor.mouseUp(shiftMouse(editor, p, false));
    }
};

} // namespace

// Regression test for FRO802: Shift-click on the canvas did not select several macros.
TEST(MacroMultiSelect, ShiftClickingTwoFoldedCardsSelectsBothAndAgainTakesOneOut) {
    Patch p;
    const auto a = p.macroAt(100, 100, true);
    const auto b = p.macroAt(100, 500, true);

    p.shiftClickCard(a);
    p.shiftClickCard(b);
    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(a));
    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(b)) << "each card reads as selected";

    p.shiftClickCard(a);
    EXPECT_FALSE(p.editor.getMacroController().isMacroInSelection(a)) << "a second Shift-click takes it out";
    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(b));
}

TEST(MacroMultiSelect, ShiftClickingTheNameChipsOfOpenMacrosSelectsThemAll) {
    Patch p;
    const auto a = p.macroAt(100, 100, false);
    const auto b = p.macroAt(100, 500, false);

    p.shiftClickChip(a);
    p.shiftClickChip(b);
    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(a));
    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(b));

    p.shiftClickChip(a);
    EXPECT_FALSE(p.editor.getMacroController().isMacroInSelection(a));
    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(b));
}

TEST(MacroMultiSelect, FoldAndPackFoldsEveryMacroShiftClickSelected) {
    Patch p;
    const auto a = p.macroAt(100, 100, false);
    const auto b = p.macroAt(100, 500, false);
    const auto untouched = p.macroAt(100, 900, false);

    p.shiftClickChip(a);
    p.shiftClickChip(b);
    p.editor.getMacroController().foldAndPackSelectionMacros();

    EXPECT_TRUE(p.collapsed(a));
    EXPECT_TRUE(p.collapsed(b));
    EXPECT_FALSE(p.collapsed(untouched)) << "a macro that was not selected stays open";
}

TEST(MacroMultiSelect, ACmdMarqueeAcrossFoldedCardsSelectsThem) {
    Patch p;
    const auto a = p.macroAt(100, 100, true);
    const auto b = p.macroAt(100, 500, true);
    const auto outside = p.macroAt(900, 100, true);

    const auto covered = p.card(a).getBounds().getUnion(p.card(b).getBounds()).expanded(20);
    p.editor.mouseDown(shiftMouse(p.editor, covered.getTopLeft(), false, false, true));
    p.editor.mouseDrag(shiftMouse(p.editor, covered.getBottomRight(), true, false, true));
    p.editor.mouseUp(shiftMouse(p.editor, covered.getBottomRight(), true, false, true));

    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(a));
    EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(b));
    EXPECT_FALSE(p.editor.getMacroController().isMacroInSelection(outside));
}

// ---- A Cmd press on a chip, a folded card or open-hull space: a drag keeps its own move, a click picks or drops ----

namespace {
void cmdGesture(juce::Component& comp, juce::Point<int> from, juce::Point<int> to) {
    const juce::ModifierKeys cmd(juce::ModifierKeys::leftButtonModifier | juce::ModifierKeys::commandModifier);
    const auto event = [&](juce::Point<int> at, bool dragged) {
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), at.toFloat(), cmd, 0.0f, 0.0f, 0.0f,
                                0.0f, 0.0f, &comp, &comp, juce::Time::getCurrentTime(), from.toFloat(),
                                juce::Time::getCurrentTime(), 1, dragged);
    };
    comp.mouseDown(event(from, false));
    if (from != to)
        comp.mouseDrag(event(to, true));
    comp.mouseUp(event(to, from != to));
}
} // namespace

TEST(MacroMultiSelect, CmdClickingFoldedCardsAndOpenChipsPicksAndDropsThem) {
    for (const bool folded : {true, false}) {
        Patch p;
        const auto a = p.macroAt(100, 100, folded);
        const auto b = p.macroAt(100, 600, folded);
        p.editor.clearSelection();
        const auto click = [&](const juce::String& id) {
            if (folded)
                cmdGesture(p.card(id), {10, 10}, {10, 10});
            else
                cmdGesture(p.editor, p.chipPoint(id), p.chipPoint(id));
        };
        auto& ctl = p.editor.getMacroController();
        click(a);
        click(b);
        EXPECT_TRUE(ctl.isMacroInSelection(a) && ctl.isMacroInSelection(b)) << "folded " << folded;
        click(a);
        EXPECT_FALSE(ctl.isMacroInSelection(a)) << "folded " << folded;
        EXPECT_TRUE(ctl.isMacroInSelection(b)) << "folded " << folded;
        EXPECT_FALSE(p.editor.isMarqueeActive());
    }
}

TEST(MacroMultiSelect, CmdDraggingAFoldedCardOrAChipStillMovesTheMacroWithoutABox) {
    for (const bool folded : {true, false}) {
        Patch p;
        const auto a = p.macroAt(100, 100, folded);
        p.editor.clearSelection();
        const auto before = p.editor.getMacroController().macroHullBounds(a).getPosition();
        const auto cardBefore = folded ? p.card(a).getPosition() : juce::Point<int>();
        if (folded) {
            cmdGesture(p.card(a), {10, 10}, {110, 90});
            EXPECT_NE(p.card(a).getPosition(), cardBefore);
        } else {
            const auto chip = p.chipPoint(a);
            cmdGesture(p.editor, chip, chip + juce::Point<int>(120, 90));
            EXPECT_NE(p.editor.getMacroController().macroHullBounds(a).getPosition(), before);
        }
        EXPECT_FALSE(p.editor.isMarqueeActive());
        EXPECT_TRUE(p.editor.getMacroController().isMacroInSelection(a)) << "the drag moved it, it did not toggle";
    }
}
