#pragma once

// MacroControllerPanel.h: one Macros controller's settings (name, polarity, look, curve) in a small panel beside its
// control, from "Edit controller..." or the cardOpenEditor key, on a Macros card and on a folded macro's face. The
// panel is Edit Layout's CardLayoutControlPanel without what belongs to the layout.
// docs/layout/macro-controller-settings.md.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

class GraphEditor;

namespace synth::ui {

inline constexpr const char* kEditControllerMenuItem = "Edit controller...";

/** Which controller, by keys only: every write can rebuild the card its control is on. */
struct MacroController {
    juce::String macroId; ///< The folded macro whose face shows the control; empty on the Macros card itself.
    juce::AudioProcessorGraph::NodeID bank;
    juce::String key;   ///< The control's key in that card's layout (CardItemKey.h).
    bool yAxis = false; ///< Start on an XY pad's Y controller.
};

/** The controller whose control `component` is or sits in, on a card of `editor`; nullopt for anything else. */
std::optional<MacroController> macroControllerAt(GraphEditor& editor, const juce::Component* component);
/** The same for parameter `paramId` of node `bank` on its own card; nullopt when that is no Macros controller. */
std::optional<MacroController> macroControllerOf(GraphEditor& editor, juce::AudioProcessorGraph::NodeID bank,
                                                 const juce::String& paramId);

/** Adds "Edit controller..." with its key when `controller` is set. */
void appendEditControllerMenuItem(juce::PopupMenu& menu, GraphEditor& editor,
                                  const std::optional<MacroController>& controller);

/** Opens the panel beside the control. False when the control is not on show or the project is still revealing. */
bool openMacroControllerPanel(GraphEditor& editor, const MacroController& controller);

} // namespace synth::ui
