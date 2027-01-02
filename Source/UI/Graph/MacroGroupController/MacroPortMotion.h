#pragma once

// MacroPortMotion.h
//
// The motion of a change that takes macro port jacks away (docs/macros/menu-and-membership.md "Macro jacks that are no
// longer needed"). The graph change itself stays immediate: what leaves is drawn from pictures and takes no mouse.

#include <functional>
#include <juce_audio_processors/juce_audio_processors.h>
#include <vector>

class GraphCanvasHost;

namespace macro_port_motion {

/** Runs `change`, which splices the port nodes `leaving` out (and may splice new ones in): each leaving jack shrinks
 *  away, its cables pull back or run together, new jacks and cables grow, and borders and pushed cards glide.
 *  `dissolving`: the change may remove a macro outright, so its border leaves with it. */
void run(GraphCanvasHost& host, const std::vector<juce::AudioProcessorGraph::NodeID>& leaving, bool dissolving,
         const std::function<void()>& change);

} // namespace macro_port_motion
