#pragma once

// Drives the modulation menu of a knob that takes its cable through a slot (a Drum Kit pad knob, a plugin knob):
// the keys and menus that open it, adding a first source, and closing it. Header-only; not compiled on its own.

#include "../CardBody/CardCanvas.h"
#include "UI/Graph/ModDot/ModDotController.h"
#include "UI/Graph/ModDot/ModDotPopover.h"
#include "UI/Graph/ModMatrixEndpoints.h"

namespace slot_knob_test {

/** Keeps the panel the editor opens, as a window would; destroying `held` closes it. Declare after the canvas. */
struct Panel {
    explicit Panel(cardbody_test::CardCanvas& c)
        : canvas(c) {
        canvas.editor.getModDot().popoverLauncher = [this](std::unique_ptr<juce::Component> content, juce::Component&) {
            held = std::move(content);
        };
    }
    synth::ui::ModDotPopover* get() { return dynamic_cast<synth::ui::ModDotPopover*>(held.get()); }

    /** Picks the existing source on `node` from the list, as a click on its row does. */
    void addSource(cardbody_test::NodeID node) {
        get()->openList();
        for (const auto& item : synth::ui::enumerateModSources(canvas.engine.getGraph()))
            if (item.node == node) {
                get()->addSourcePage().onPick(item);
                return;
            }
        ADD_FAILURE() << "no source offered for the node";
    }

    cardbody_test::CardCanvas& canvas;
    std::unique_ptr<juce::Component> held;
};

/** Tabs through `card` until `wanted` holds the (recorded) keyboard. */
inline bool focusByTab(ModuleComponent& card, const juce::Component& wanted) {
    card.setRecordFocusForTest(true);
    if (!card.enterFromKeyboard())
        return false;
    for (int i = 0; i < 300 && card.getRecordedFocusForTest() != &wanted; ++i)
        card.keyPressed(juce::KeyPress(juce::KeyPress::tabKey));
    return card.getRecordedFocusForTest() == &wanted;
}

/** The first item of the menu Shift+F10 opens on the focused control. */
inline juce::String shiftF10FirstItem(cardbody_test::CardCanvas& canvas, ModuleComponent& card) {
    juce::String first;
    card.setShowContextMenuHookForTest([&first](juce::PopupMenu& menu) {
        juce::PopupMenu::MenuItemIterator it(menu);
        if (it.next())
            first = it.getItem().text;
    });
    canvas.editor.showContextMenuForKeyboardFocus();
    card.setShowContextMenuHookForTest(nullptr);
    return first;
}

inline bool routedTo(cardbody_test::CardCanvas& canvas, cardbody_test::NodeID dest, int channel) {
    for (const auto& routing : canvas.engine.getModulationRoutings())
        if (routing.destNodeID == dest && routing.destChannelIndex == channel)
            return true;
    return false;
}

} // namespace slot_knob_test
