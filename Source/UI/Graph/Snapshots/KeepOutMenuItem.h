#pragma once

// KeepOutMenuItem: the "Keep out of snapshots" item in the right-click menu of a knob that snapshots can move. Every
// control menu gets it through midilearn::appendNodeMidiLearnItems, so no menu adds it itself.
// docs/modules/snapshots.md#keeping-a-knob-out.

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

class GraphEditor;

namespace synth::ui {

/** Appends the item, ticked while the knob is kept out; nothing for a knob that no saved snapshot reaches. A pick is
    one undo step and does nothing once `stillThere` answers false. */
void appendKeepOutItem(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                       const juce::String& paramId, std::function<bool()> stillThere);

} // namespace synth::ui
