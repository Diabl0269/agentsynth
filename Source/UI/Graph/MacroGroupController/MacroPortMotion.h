#pragma once

// MacroPortMotion.h
//
// The motion of a change that takes macro port jacks away (docs/macros/menu-and-membership.md "Macro jacks that are no
// longer needed"). The graph change itself stays immediate: what leaves is drawn from pictures and takes no mouse.

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

class GraphCanvasHost;
namespace synth {
class MacroSet;
}

namespace macro_port_motion {

/** Runs `change`, which splices the port nodes `leaving` out (and may splice new ones in): each leaving jack shrinks
 *  away, its cables pull back or run together, new jacks and cables grow, and borders and pushed cards glide.
 *  `dissolving`: the change may remove a macro outright, so its border leaves with it. */
void run(GraphCanvasHost& host, const std::vector<juce::AudioProcessorGraph::NodeID>& leaving, bool dissolving,
         const std::function<void()>& change);

/** For a drag, whose own motion already carries the cables and borders: runs `change` with the `leaving` jacks (and a
 *  macro the change removes) shrinking away instead of vanishing. */
void ghostLeaving(GraphCanvasHost& host, const std::vector<juce::AudioProcessorGraph::NodeID>& leaving,
                  const std::function<void()>& change);

/** A cable cut that may prune jacks: as run(), with every jack a candidate (a surviving one leaves no ghost), since
 *  which go is only known afterwards. It arms the cable motion itself. */
void runCut(GraphCanvasHost& host, const std::function<void()>& change);

/** For an ungroup that also unfolds closed macros: the open macros' `leaving` jacks shrink away and their cables run
 *  together, leaving the unfolding modules' cables to the fold. No `leaving` jack, no motion of its own. */
void runBesideUnfold(GraphCanvasHost& host, const std::vector<juce::AudioProcessorGraph::NodeID>& leaving,
                     const std::function<void()>& change);

/** How many port jacks the macros hold: a removal that lowers it took one away, cables and all. */
size_t jackCount(const synth::MacroSet& macros);

} // namespace macro_port_motion
