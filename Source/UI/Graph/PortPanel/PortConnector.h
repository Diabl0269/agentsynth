#pragma once

// PortConnector.h -- the ways the port connections panel (and the cable drag) put a new connection on the graph, in
// one place so they cannot drift apart. A friend of GraphEditor: it needs the same private seams the cable drop used
// (the Track In auto channel, the macro auto ports, the slide of a cable out of a minted port).
//
//  * connectJacks         the drop rules for two jacks: a poly fan, MIDI, a mono CV jack through its attenuverter, the
//                         macro-boundary auto ports and a Track In's auto channel. The cable drag calls it on a
//                         release; the panel calls it for a picked jack.
//  * connectToJack/Knob   what a panel pick does: one undo step, the new cable growing out of its source jack.
//  * addModuleAndConnect  a new module beside the jack's card (or where a cable was released), cabled to the jack:
//                         the card, its place, the cable and any macro join, as ONE undo step.
//
// docs/layout/cables.md#port-connections-panel.

#include "PortConnectionList.h"
#include <optional>
#include <vector>

class ModuleBase;

namespace synth {
class ConnectionIndex;
struct PitchSource;
} // namespace synth

namespace synth::ui {

class PortConnector {
public:
    struct Result {
        bool connected = false;        // the connection was made
        bool mintedMacroPorts = false; // the cable crossed a macro boundary and macro ports were made for it
    };

    /** Wires `srcId`'s output `srcJack` to `dstId`'s input `dstJack` (VISIBLE jack indices; a MIDI jack passes the
     *  MIDI channel index) with the rules of a completed cable drag. `recordUndo` false leaves the undo step to the
     *  caller. With `slideFrom` (a canvas point) the cables a macro-boundary drop makes slide in from there. A module
     *  whose per-note mode needs pitch and that this cable gives a Pitch source for the first time gets its Pitch
     *  cable in the same undo step; no other cable ever does. */
    static Result connectJacks(GraphEditor& editor, juce::AudioProcessorGraph::NodeID srcId, int srcJack,
                               juce::AudioProcessorGraph::NodeID dstId, int dstJack, bool isMidi, bool recordUndo,
                               std::optional<juce::Point<float>> slideFrom = std::nullopt);

    /** Cables `jack` to `other` (an output and an input, either way round) with the drop rules, as one undo step; the
     *  new cable grows out of its source jack. */
    static Result connectToJack(GraphEditor& editor, const PortRef& jack, const PortRef& other);

    /** The output `jack` onto raw CV channel `destChannel` of `destNode`: a routing at the mod dot's new-source
     *  depth, one undo step, the cable growing in. True when it was made. */
    static bool connectToKnob(GraphEditor& editor, const PortRef& jack, juce::AudioProcessorGraph::NodeID destNode,
                              int destChannel);

    /** Where a module goes when a cable was released on the canvas, and the jack or knob of it the cable lands on. */
    struct DropTarget {
        juce::Point<int> canvasPos; // the card's near edge lands here
        juce::String port;          // jackForPortName's name
    };

    /** A new module of factory type `typeName`, cabled to `jack`, as ONE undo step: beside `jack`'s card on its first
     *  jack that can take the cable, or with `drop` at that point on that named jack. A `drop` inside an expanded
     *  macro's border joins that macro. With `growFrom` (canvas coordinates) the card grows out of that rect. The new
     *  node, or an invalid id when it could not be made. */
    static juce::AudioProcessorGraph::NodeID addModuleAndConnect(GraphEditor& editor, const PortRef& jack,
                                                                 const juce::String& typeName,
                                                                 std::optional<DropTarget> drop = std::nullopt,
                                                                 juce::Rectangle<int> growFrom = {});

    /** The visible jack of `module` named `port` on its `wantInput` side: a jack label, a modulation target's name (a
     *  knob) or "Audio" for its first audio jack. MIDI answers the MIDI channel index; -1 when it has none. */
    static int jackForPortName(const ModuleBase& module, const juce::String& port, bool wantInput, bool isMidi);

    /** The first visible jack of a throwaway `typeName` module that can take a cable from `jack` (an output wants an
     *  input of the same kind and the other way round); -1 when it has none. MIDI answers the MIDI channel index. */
    static int firstCompatibleJack(const juce::String& typeName, const PortRef& jack);

    /** The raw output channel a routing reads for visible output `jack` of `node`; -1 when the node is gone. */
    static int rawSourceChannel(GraphEditor& editor, juce::AudioProcessorGraph::NodeID node, int jack);

    /** The Pitch source of the voices `module` plays, for its per-note modes: over the audio into a Custom Filter, and
     *  over the whole voice chain for a module whose notes go to its snapshots. */
    static std::optional<synth::PitchSource> notePitchSource(GraphEditor& editor, const synth::ConnectionIndex& cables,
                                                             juce::AudioProcessorGraph::NodeID module);
    /** Cables that source into the module's Pitch input, by the path of a hand-drawn cable and with no undo record of
     *  its own. False when there is no source, no Pitch input or already a cable in it. */
    static bool connectNotePitch(GraphEditor& editor, juce::AudioProcessorGraph::NodeID module);

private:
    /** Modules whose per-note mode needs a Pitch cable and that have neither the cable nor a source for it yet. */
    static std::vector<juce::AudioProcessorGraph::NodeID> modulesWaitingForPitch(GraphEditor& editor);
    /** Gives each of `waiting` its Pitch cable when a Pitch source has appeared since; true when any was made. */
    static bool cableModulesNowFed(GraphEditor& editor, const std::vector<juce::AudioProcessorGraph::NodeID>& waiting,
                                   bool recordUndo);
    /** connectJacks' rules for the two jacks, before the Pitch cables the new one makes available. */
    static Result connectJacksByRules(GraphEditor& editor, juce::AudioProcessorGraph::NodeID srcId, int srcJack,
                                      juce::AudioProcessorGraph::NodeID dstId, int dstJack, bool isMidi,
                                      bool recordUndo, std::optional<juce::Point<float>> slideFrom);
};

} // namespace synth::ui
