// UpstreamPitchSource.cpp -- finds the Pitch cable feeding a voice chain, for the Custom filter's per-note modes and
// the snapshots'.
#include "UpstreamPitchSource.h"
#include "Modules/ModuleBase.h"
#include "Modules/PolyMidiModule.h"
#include <deque>
#include <set>

namespace synth {

namespace {
using NodeID = juce::AudioProcessorGraph::NodeID;

ModuleBase* moduleOf(const juce::AudioProcessorGraph& graph, NodeID id) {
    auto* node = graph.getNodeForId(id);
    return node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
}

/** The Pitch output of `node`, if it has one. */
std::optional<PitchSource> pitchOutputOf(const juce::AudioProcessorGraph& graph, NodeID node) {
    if (auto* base = moduleOf(graph, node))
        for (int ch = 0; ch < base->getTotalNumOutputChannels(); ++ch)
            if (const auto out = base->mapOutputChannel(ch); out.role == PortRole::Pitch && out.isPolyGroupHead)
                return PitchSource{node, out.visibleJackIndex};
    return std::nullopt;
}

/** The nearest source of pitch over the Pitch and Gate cables of the voice chain into `module`, its own included. A
    voice's envelope is a per-voice CV, so those cables count as part of the chain here. */
std::optional<PitchSource> pitchSourceIntoVoices(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                                                 NodeID module) {
    std::deque<NodeID> queue{module};
    std::set<juce::uint32> seen{module.uid};
    while (!queue.empty()) {
        const NodeID at = queue.front();
        queue.pop_front();
        auto* base = moduleOf(graph, at);
        if (base == nullptr)
            continue;
        for (const auto& c : cables.into(at)) {
            auto* from = moduleOf(graph, c.source.nodeID);
            if (from == nullptr || c.destination.channelIndex == juce::AudioProcessorGraph::midiChannelIndex)
                continue;
            const auto port = base->mapInputChannel(c.destination.channelIndex);
            const auto out = from->mapOutputChannel(c.source.channelIndex);
            if (port.role == PortRole::Pitch) {
                if (port.isPolyGroupHead)
                    return PitchSource{c.source.nodeID, out.visibleJackIndex};
            } else if (port.role == PortRole::Gate || out.role == PortRole::Gate || out.role == PortRole::Pitch) {
                if (const auto source = pitchOutputOf(graph, c.source.nodeID))
                    return source;
            } else if ((port.role == PortRole::Audio || (port.role == PortRole::ModCV && port.polyVoiceSpan > 1)) &&
                       seen.insert(c.source.nodeID.uid).second) {
                queue.push_back(c.source.nodeID);
            }
        }
    }
    return std::nullopt;
}
} // namespace

bool hasPitchCable(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph, NodeID module) {
    auto* base = moduleOf(graph, module);
    if (base == nullptr)
        return false;
    for (const auto& c : cables.into(module))
        if (c.destination.channelIndex != juce::AudioProcessorGraph::midiChannelIndex &&
            base->mapInputChannel(c.destination.channelIndex).role == PortRole::Pitch)
            return true;
    return false;
}

std::optional<PitchSource> upstreamPitchSource(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                                               NodeID module) {
    std::deque<NodeID> queue{module};
    std::set<juce::uint32> seen{module.uid};
    while (!queue.empty()) {
        const NodeID at = queue.front();
        queue.pop_front();
        auto* base = moduleOf(graph, at);
        if (base == nullptr)
            continue;
        for (const auto& c : cables.into(at)) {
            if (c.destination.channelIndex == juce::AudioProcessorGraph::midiChannelIndex)
                continue;
            const auto port = base->mapInputChannel(c.destination.channelIndex);
            auto* source = moduleOf(graph, c.source.nodeID);
            const auto out = source != nullptr ? source->mapOutputChannel(c.source.channelIndex) : LogicalPort{};
            // A mono Oscillator's pitch jack is a plain CV input, so the cable also counts when a Pitch output feeds
            // it.
            const bool carriesPitch = (port.role == PortRole::Pitch && port.isPolyGroupHead) ||
                                      (out.role == PortRole::Pitch && out.isPolyGroupHead);
            if (carriesPitch && at != module) {
                if (source != nullptr)
                    return PitchSource{c.source.nodeID, out.visibleJackIndex};
            } else if (port.role == PortRole::Audio && seen.insert(c.source.nodeID.uid).second) {
                queue.push_back(c.source.nodeID);
            }
        }
    }
    return std::nullopt;
}

// Only a poly fan carries the voices on: past a sum, what plays is no longer one note a channel.
std::optional<PitchSource> voicePitchSource(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                                            NodeID module) {
    if (const auto upstream = upstreamPitchSource(cables, graph, module))
        return upstream;
    std::deque<NodeID> queue{module};
    std::set<juce::uint32> seen{module.uid};
    while (!queue.empty()) {
        const NodeID at = queue.front();
        queue.pop_front();
        if (const auto source = pitchSourceIntoVoices(cables, graph, at))
            return source;
        auto* base = moduleOf(graph, at);
        if (base == nullptr)
            continue;
        for (const auto& c : cables.outOf(at)) {
            if (c.source.channelIndex == juce::AudioProcessorGraph::midiChannelIndex)
                continue;
            const auto port = base->mapOutputChannel(c.source.channelIndex);
            if (port.isPolyGroupHead && port.polyVoiceSpan > 1 && seen.insert(c.destination.nodeID.uid).second)
                queue.push_back(c.destination.nodeID);
        }
    }
    return std::nullopt;
}

std::optional<unsigned> heldVoicesAt(const ConnectionIndex& cables, const juce::AudioProcessorGraph& graph,
                                     NodeID module) {
    auto* base = moduleOf(graph, module);
    if (base == nullptr)
        return std::nullopt;
    for (const auto& c : cables.into(module))
        if (c.destination.channelIndex != juce::AudioProcessorGraph::midiChannelIndex &&
            base->mapInputChannel(c.destination.channelIndex).role == PortRole::Pitch)
            if (const auto* notes = dynamic_cast<const PolyMidiModule*>(moduleOf(graph, c.source.nodeID)))
                return (unsigned)notes->getActiveVoiceMask();
    if (hasPitchCable(cables, graph, module))
        return std::nullopt;
    if (const auto source = voicePitchSource(cables, graph, module))
        if (const auto* notes = dynamic_cast<const PolyMidiModule*>(moduleOf(graph, source->node)))
            return (unsigned)notes->getActiveVoiceMask();
    return std::nullopt;
}

} // namespace synth
