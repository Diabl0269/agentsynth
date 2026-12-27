#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_core/juce_core.h>
#include <map>
#include <set>
#include <utility>
#include <vector>

namespace synth {

// Which timeline track "plays" which graph node, so an automation lane can sit on the track whose module it
// moves (docs/timeline/automation.md#which-track-a-lane-lands-on). Pure: uuids and edges in, a map out, so it is
// testable without a graph.
//
// This is the same claim auto-arrange makes for its track rows (HierarchicalArrange.cpp assignRows,
// docs/layout/layout.md#auto-arrange), with one difference: arrange gives a block reachable from two tracks to the
// EARLIER track, because a block has to sit in some row; here a node two tracks reach (the master bus, a shared
// effect) belongs to NO track, because moving a lane onto "the first track that happens to reach it" would hide it
// somewhere arbitrary. Keep the two rules in step when either changes.
struct OwnershipGraph {
    std::vector<juce::String> nodes;                              // node uuids
    std::vector<std::pair<juce::String, juce::String>> flowEdges; // every other graph connection (audio/CV/MIDI)
    std::vector<std::pair<juce::String, juce::String>> modEdges;  // modulation routings, source -> destination
    // Cables into a sidechain key, left out of `flowEdges`: a kick that ducks a bass does not play it, so no rule goes
    // forward over one; what only feeds a key still joins the track it keys (rule 2).
    std::vector<std::pair<juce::String, juce::String>> keyEdges;
    // Control-signal nodes (LFO, Attenuverter): a cable into or out of one carries modulation, not the track's
    // signal, so it never counts as flow. A cable OUT of one is a modulation edge to its consumer, and the node
    // follows what it modulates (rule 3), even when a Macro MIDI In -> LFO retrigger cable feeds it from another
    // track.
    std::set<juce::String> controlNodes;
    // Shared sinks (the Master, Audio Output, a bus Channel Strip): where every voice ends up. A track can own one
    // (rule 1), but it never lends that ownership to a node through rule 2: a voice whose only owned neighbour is a
    // sink is not that track's.
    std::set<juce::String> sinkNodes;

    // The rest is read by resolveLaneHomes only.
    struct Group {
        juce::String id, parentId; // parentId empty at the top level
        std::vector<juce::String> members;
        TrackId track; // invalid: no track's group
    };
    std::vector<Group> groups;
    std::set<juce::String> noteSources; // nodes that can start a voice no track plays (Sequencer)
    std::set<juce::String> hiddenNodes; // no card of their own (Attenuverter): follow their target, never a group
};

// `trackStarts` is each track's start node uuid (Track In / Track Audio) in timeline order. Unowned nodes are
// absent from the result.
//
//  1. A track owns the nodes reachable forward over flow edges from its start, unless another track reaches
//     them too.
//  2. A node no track reaches but whose flow neighbours (either direction) that have an owner all share one owner
//     joins it (an instrument feeding the chain, an LFO cabled into a filter's CV jack). Repeats to a fixed point.
//     A sink node (`sinkNodes`) is never such a neighbour: a Sequencer voice with no Track In cabled into the
//     master stays unowned however many tracks the master has.
//  3. A pure modulator (modulation consumers, no modulation input, no outgoing flow edge) is invisible to 1 and
//     2 -- an LFO that takes MIDI from track A but modulates track B belongs to B. It takes the one owner its
//     owned consumers share; consumers in two tracks leave it unowned.
std::map<juce::String, TrackId> resolveTrackOwners(const OwnershipGraph& graph,
                                                   const std::vector<std::pair<TrackId, juce::String>>& trackStarts);

/** Where a node's automation lanes belong: a track, or one of the headings lanes no track plays are listed under. */
struct LaneHome {
    enum class Kind { Track, Voice, Shared, Bus };
    Kind kind = Kind::Voice;
    TrackId track;      // Kind::Track only
    juce::String start; // Voice: the node the voice is keyed by. Bus: the sink node. Else empty
    bool operator==(const LaneHome& o) const { return kind == o.kind && track == o.track && start == o.start; }
    bool operator!=(const LaneHome& o) const { return !(*this == o); }
};

struct NodeHome {
    LaneHome home;
    std::set<int> trackStartIndices; // the tracks that use the node, as indices into `trackStarts`
    std::set<juce::String> voices;   // the voices that use it, by voice start
};

/** A home for every node in `graph.nodes`. A node absent from the graph has none: its lanes stay where they are.
 *  Precedence: inside a track's group (nested too), else a single cable owner, else no track (voice, Shared or bus).
 *  A sink is only ever a track's through a group. */
std::map<juce::String, NodeHome> resolveLaneHomes(const OwnershipGraph& graph,
                                                  const std::vector<std::pair<TrackId, juce::String>>& trackStarts);

} // namespace synth
