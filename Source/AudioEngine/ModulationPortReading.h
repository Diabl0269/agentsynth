#pragma once

// A direct or poly cable out of a Macro port keeps no reading of its own: its ring reads the module that feeds the
// port. Message thread only. docs/modules/modulation.md.

#include "AudioEngine/ConnectionIndex.h"
#include "AudioEngine/ModulationRoutingTypes.h"
#include <functional>
#include <optional>
#include <vector>

namespace synth {

/** What drives `from`, looking back through every port (`isPort`) fed by one module. A port with several cables
 *  (a poly or stereo bus) is followed along the one cable on `from`'s channel when they all come from one module;
 *  a port fed by several modules stays the answer. `passedPorts` gets each port passed. */
juce::AudioProcessorGraph::NodeAndChannel
sourceBehindPorts(const ConnectionIndex& cables, juce::AudioProcessorGraph::NodeAndChannel from,
                  const std::function<bool(juce::AudioProcessorGraph::NodeID)>& isPort,
                  std::vector<juce::AudioProcessorGraph::NodeID>* passedPorts = nullptr);

/** Points `info` (the display info of the direct or poly `routing`) at the module behind the Macro port it leaves,
 *  taking its reading and polarity; an attenuverter there also gives its amount and bypass, from its own entry in
 *  `infos`. Leaves `info` alone when the cable leaves no port. `cables` is built on first need. */
void readBehindPort(const juce::AudioProcessorGraph& graph, std::optional<ConnectionIndex>& cables,
                    const ModulationRouting& routing, const std::vector<ModulationDisplayInfo>& infos,
                    ModulationDisplayInfo& info);

} // namespace synth
