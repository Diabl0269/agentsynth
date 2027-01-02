#pragma once

// AppUndoManagerStepLabels.h -- the plain name each undo step shows in the Undo History ("Move clip", "Add track"),
// worked out from what the step changed (private to the AppUndoManager*.cpp units).

#include <juce_audio_processors/juce_audio_processors.h>

namespace synth {
struct TransportDoc;
}

namespace undo_label {

/** What a step did, and to what. A transaction of several actions keeps the label with the highest weight. */
struct StepLabel {
    juce::String text;   // "Move clip"; never empty once a step is named
    juce::String detail; // what it acted on ("Bass", "Filter 1"); may be empty
    int weight = 0;
    juce::String channelUuid; // a channel strip's step: AppUndoManager names it by its channel (never encoded)
};

enum Weight { kFallback = 0, kValue = 1, kMove = 2, kCable = 3, kItem = 4, kTrack = 5, kNamed = 9 };

/** `live` (may be null) is the graph after the edit, for module and parameter names. */
StepLabel forGraph(const juce::var& before, const juce::var& after, juce::AudioProcessorGraph* live);
StepLabel forTimeline(const juce::var& before, const juce::var& after);
/** `graph` (the graph document after the edit) and `live` only supply module names. */
StepLabel forMacros(const juce::var& before, const juce::var& after, const juce::var& graph = {},
                    juce::AudioProcessorGraph* live = nullptr);
/** The one name of a step that changed the graph and the macros: what the user did, not the helper nodes it touched. */
StepLabel forGraphAndMacros(const juce::var& graphBefore, const juce::var& graphAfter, const juce::var& macrosBefore,
                            const juce::var& macrosAfter, juce::AudioProcessorGraph* live);
StepLabel forTransport(const synth::TransportDoc& before, const synth::TransportDoc& after);
StepLabel forParameter(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node,
                       const juce::String& paramId);
StepLabel forPosition(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node);
StepLabel forNodeState(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node);
StepLabel fixed(const juce::String& text, int weight = kFallback);

/** The transaction name that carries `label` and the step's id; decode() reads it back (false for a name this
 *  manager did not write, whose whole text is then the label). */
juce::String encode(const StepLabel& label, int id);
bool decode(const juce::String& name, StepLabel& label, int& id);

} // namespace undo_label
