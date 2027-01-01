#pragma once

// What a modulation source does to the knobs it drives, as numbers: one row per knob, with the value the knob really
// reaches (every cable on it, not only this source's) in the parameter's own text. Read-only and message thread only;
// nodes are looked up by id on every call, so no row ever holds a processor. docs/layout/visualizers.md.

#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

class GraphEditor;

namespace synth::ui {

/** Which cables a readout is about: everything `source` drives, or only the one behind `attenuverter`. */
struct ModReadoutQuery {
    juce::AudioProcessorGraph::NodeID source;
    juce::AudioProcessorGraph::NodeID attenuverter;
};

struct ModReadoutRow {
    juce::AudioProcessorGraph::NodeID card; ///< The module whose knob this is.
    int destChannel = 0;
    juce::String name;     ///< "Filter 1 Cutoff"
    juce::String value;    ///< The knob's value with its unit, "1.2 kHz"
    float position = 0.0f; ///< That value on the knob's own 0..1 travel.
    float low = 0.0f;      ///< The reach of the cables on the knob, on the same travel.
    float high = 0.0f;
    bool resting = false; ///< This source moves nothing just now (cable off, module off, envelope at rest).
    int otherCables = 0;  ///< Live cables from other sources that the value includes.
};

/** The knobs `query` drives, the one connected last first. A direct cable has no order and comes last. */
std::vector<ModReadoutRow> modReadoutRows(GraphEditor& editor, const ModReadoutQuery& query);

/** What the module `source` is called ("LFO 1"); empty when it is gone. */
juce::String modReadoutSourceTitle(GraphEditor& editor, juce::AudioProcessorGraph::NodeID source);

/** Whether any cable leaves `source` at all, to a knob or not: what the trigger's tip says when no row exists. */
bool modReadoutSourceHasCables(GraphEditor& editor, juce::AudioProcessorGraph::NodeID source);

/** "Filter 1 Cutoff with 1 other cable": empty when no other cable adds to the value. */
juce::String modReadoutOtherCablesText(int otherCables);

} // namespace synth::ui
