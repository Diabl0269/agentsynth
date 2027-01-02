#pragma once

// KeepOutMenuRig.h -- a right click on a control of a card, and "Keep out of snapshots" in the menu it opens.
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/MidiRemote/NodeParamMenu.h"
#include <gtest/gtest.h>
#include <optional>

namespace keep_out_test {

/** The menu a right click on `control` opens on `card`. */
inline juce::PopupMenu menuOf(ModuleComponent& card, juce::Component& control) {
    juce::PopupMenu captured;
    card.setShowContextMenuHookForTest([&captured](juce::PopupMenu& menu) { captured = menu; });
    const auto centre = control.getLocalBounds().toFloat().getCentre();
    const auto now = juce::Time::getCurrentTime();
    const juce::MouseEvent press(juce::Desktop::getInstance().getMainMouseSource(), centre,
                                 juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 0.0f, 0.0f, 0.0f, 0.0f,
                                 0.0f, &control, &control, now, centre, now, 1, false);
    control.mouseDown(press);
    card.mouseDown(press);
    control.mouseUp(press);
    card.setShowContextMenuHookForTest(nullptr);
    return captured;
}

inline std::optional<juce::PopupMenu::Item> keepOutItem(const juce::PopupMenu& menu) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == synth::ui::actiontext::kKeepOutOfSnapshots)
            return it.getItem();
    return {};
}

/** Picks the item; its tick before the pick. */
inline bool pick(const juce::PopupMenu& menu) {
    const auto item = keepOutItem(menu);
    if (!item.has_value()) {
        ADD_FAILURE() << "the menu has no Keep out of snapshots";
        return false;
    }
    item->action();
    return item->isTicked;
}

inline juce::PopupMenu sharedItems(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                                   const juce::String& paramId) {
    juce::PopupMenu menu;
    synth::ui::midilearn::appendNodeMidiLearnItems(menu, editor, node, paramId, "Knob", [] { return true; });
    return menu;
}

} // namespace keep_out_test
