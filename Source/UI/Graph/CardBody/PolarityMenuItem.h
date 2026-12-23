#pragma once

// PolarityMenuItem.h (docs/layout/polarity-mark.md): the "Bipolar" item a Macros control's right-click menu carries,
// ticked while the controller is bipolar. Picking it flips the controller's polarity through the same undo step Edit
// Layout's Uni / Bi switch takes. The same write serves the chip on the control and its key.

#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

class AppUndoManager;
class GraphEditor;

namespace synth {

/** The menu's words for the item. */
inline constexpr const char* kBipolarMenuItem = "Bipolar";

/** Adds the ticked "Bipolar" item for `paramId` when node `nodeId` is a Macros bank and `paramId` one of its
 *  controllers; nothing otherwise. True when it added the item. */
bool appendPolarityMenuItem(juce::PopupMenu& menu, GraphEditor& editor, ::AppUndoManager* undo,
                            juce::AudioProcessorGraph::NodeID nodeId, const juce::String& paramId);

/** Sets Macros controller `index` of node `nodeId` to bipolar (or unipolar) as one undo step: the write the menu item,
 *  the control's chip and the key all make, and the one Edit Layout's Uni / Bi switch makes. */
bool toggleMacroPolarity(GraphEditor& editor, ::AppUndoManager* undo, juce::AudioProcessorGraph::NodeID nodeId,
                         int index);
bool setMacroPolarity(GraphEditor& editor, ::AppUndoManager* undo, juce::AudioProcessorGraph::NodeID nodeId, int index,
                      bool bipolar);

} // namespace synth
