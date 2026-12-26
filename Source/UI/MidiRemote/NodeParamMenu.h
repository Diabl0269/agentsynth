#pragma once

// NodeParamMenu: the Automate item and the MIDI Learn block of one parameter of one graph node, acting through
// GraphEditor's owner callbacks. A module card and a folded macro's face both build their control menus from these, so
// the two menus cannot differ. A popup's actions run later, so each re-asks whether what it was built on is still
// there.

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <juce_gui_basics/juce_gui_basics.h>

class GraphEditor;

namespace synth::ui::midilearn {

/** Asked when an item is picked: false drops the action. */
using StillThere = std::function<bool()>;

/** True while `source`, the component that built the menu, is alive. */
StillThere whileAlive(juce::Component& source);

/** What a control's menu calls `param`: the name the user gave a Macros controller, else the parameter's own. */
juce::String paramMenuName(const juce::AudioProcessor* module, const juce::RangedAudioParameter& param);

/** paramMenuName() of a node's parameter as it is now; empty when the node or the parameter is gone. */
juce::String paramNameNow(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node, const juce::String& paramId);

/** Appends "Automate '<displayName>'". */
void appendAutomateItem(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                        const juce::String& paramId, const juce::String& displayName, StillThere stillThere);

/** The title the node's card shows ("Filter", or the name the user gave it), numbered "Filter 1", "Filter 2" when two
 *  cards share one, as the selection chips name them; empty when the node is gone. */
juce::String nodeOwnerName(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node);

/** Appends MIDI Learn (and, for a mapped parameter, Forget and Edit assignment); nothing when MIDI Remote is not
 *  wired or `paramId` is empty. With the AI panel wired it ends with "Ask Synthy about this" for the control. */
void appendNodeMidiLearnItems(juce::PopupMenu& menu, GraphEditor& editor, juce::AudioProcessorGraph::NodeID node,
                              const juce::String& paramId, const juce::String& displayName, StillThere stillThere);

} // namespace synth::ui::midilearn
