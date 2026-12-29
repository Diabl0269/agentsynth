#pragma once

#include <juce_audio_processors/juce_audio_processors.h>

class GraphEditor;
class ModuleComponent;

// A Drum Sequencer and the Drum Kit it plays: which one a cable joins, and the kit's "Drum machine" button when no
// track plays the kit. docs/modules/drum-sequencer.md#the-card, docs/modules/drum-kit.md.
namespace synth::ui {

class DrumSequencerCardView;

/** The first Drum Kit `sequencer`'s Midi Out reaches, through macro ports; an invalid id when none. */
juce::AudioProcessorGraph::NodeID kitPlayedBy(juce::AudioProcessorGraph& graph,
                                              juce::AudioProcessorGraph::NodeID sequencer);
/** The Drum Sequencer that plays `kit`; an invalid id when none does. */
juce::AudioProcessorGraph::NodeID drumSequencerPlaying(juce::AudioProcessorGraph& graph,
                                                       juce::AudioProcessorGraph::NodeID kit);

/** Moves to the Drum Sequencer that plays `kit` with the keyboard on its first step; when there is none, adds one
 *  cabled to the kit's Midi In as one undo step first. The card grows out of `button` (canvas coordinates). */
juce::AudioProcessorGraph::NodeID openDrumSequencerForKit(GraphEditor& editor, juce::AudioProcessorGraph::NodeID kit,
                                                          juce::Rectangle<int> button);

/** Gives every Drum Sequencer that a new cable just joined to a kit the kit's rows now, the cards round it making room;
 *  its own part of the open undo step when `recordUndo`. */
void takeKitsNowPlayed(GraphEditor& editor, bool recordUndo);

/** The card's grid view, or null for any other card. */
DrumSequencerCardView* drumSequencerViewOf(const ModuleComponent& card);
/** Tells that view the card is letting go of its module; nothing for any other card. */
void detachDrumSequencerView(const ModuleComponent& card);

} // namespace synth::ui
