// Concern: modulation routing — the attenuverter-chain/DirectCV/PolyBus routing model exposed to the Mod Matrix and
// cable rendering, plus module auto-naming.

#include "AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "AudioEngine/ModulationPortReading.h"
#include "Modules/AttenuverterModule.h"
#include "Modules/MacroControlModule.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include <algorithm>
#include <map>
#include <set>
#include <utility>

namespace {
// A direct modulator's reading, taken from its visual ring in place (no copy).
float readVisualPeak(const VisualBuffer* vb) { return vb != nullptr ? vb->peakAbs() : 0.0f; }
// The ring sits at the sample as it is now, sign and all, like an attenuverter's; the peak only lights the cable.
float readVisualNow(const VisualBuffer* vb) { return vb != nullptr ? vb->latest() : 0.0f; }
} // namespace

// The cables are taken once (synth::ConnectionIndex): a scan of getConnections() per attenuverter made every caller --
// the canvas tick, the timeline's modulator rows, each edit's track-ownership pass -- O(routings x cables log cables).
std::vector<AudioEngine::ModulationRouting> AudioEngine::getModulationRoutings() const {
    std::vector<ModulationRouting> routings;
    const synth::ConnectionIndex cables(mainProcessorGraph);
    // --- Pass 1: AttenuverterChain routings (unchanged) ---
    for (auto* node : mainProcessorGraph.getNodes()) {
        if (auto* atten = dynamic_cast<AttenuverterModule*>(node->getProcessor())) {
            ModulationRouting r;
            r.kind = RoutingKind::AttenuverterChain;
            r.attenuverterNodeID = node->nodeID;
            r.voiceCount = 1;
            r.role = PortRole::ModCV;

            // Find source: first connection whose destination is (node, channel 0)
            for (auto& conn : cables.into(node->nodeID)) {
                if (conn.destination.channelIndex == 0) {
                    r.sourceNodeID = conn.source.nodeID;
                    r.sourceChannelIndex = conn.source.channelIndex;
                    r.hasSource = true;
                    break;
                }
            }

            // Find dest: first connection whose source is (node, channel 0)
            for (auto& conn : cables.outOf(node->nodeID)) {
                if (conn.source.channelIndex == 0) {
                    r.destNodeID = conn.destination.nodeID;
                    r.destChannelIndex = conn.destination.channelIndex;
                    r.hasDest = true;
                    break;
                }
            }

            // Bypass state
            if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor()))
                r.isBypassed = module->isBypassed();

            // Signal visualization values
            r.modSignalValue = atten->getLastModValue();
            r.modSignalPeak = atten->getLastOutputPeak();

            // sourceVisibleJack / destVisibleJack: left as 0 (not consumed yet)

            routings.push_back(r);
        }
    }

    // --- Pass 2: DirectCV / PolyBus routings ---

    // Collect candidate direct edges: connections where neither endpoint is an AttenuverterModule
    // and the destination channel maps to role == ModCV on the dest module.
    struct CandidateEdge {
        juce::AudioProcessorGraph::NodeID srcNodeID;
        int srcChannel;
        juce::AudioProcessorGraph::NodeID dstNodeID;
        int dstChannel;
    };
    std::vector<CandidateEdge> candidates;

    for (auto& conn : cables.all()) {
        if (conn.source.isMIDI())
            continue;

        auto* srcNode = mainProcessorGraph.getNodeForId(conn.source.nodeID);
        auto* dstNode = mainProcessorGraph.getNodeForId(conn.destination.nodeID);
        if (!srcNode || !dstNode)
            continue;

        // Skip if either endpoint is an attenuverter
        if (dynamic_cast<AttenuverterModule*>(srcNode->getProcessor()))
            continue;
        if (dynamic_cast<AttenuverterModule*>(dstNode->getProcessor()))
            continue;

        auto* dstModule = dynamic_cast<ModuleBase*>(dstNode->getProcessor());
        if (!dstModule)
            continue;

        LogicalPort dstPort = dstModule->mapInputChannel(conn.destination.channelIndex);
        // Accept ModCV (parameter modulation), Pitch (poly pitch fan), and Gate (poly gate fan).
        // Exclude Audio (osc->filter / filter->VCA audio fans) and Other/Midi.
        if (dstPort.role != PortRole::ModCV && dstPort.role != PortRole::Pitch && dstPort.role != PortRole::Gate)
            continue;

        candidates.push_back(
            {conn.source.nodeID, conn.source.channelIndex, conn.destination.nodeID, conn.destination.channelIndex});
    }

    // Group candidates by (srcNodeID, dstNodeID)
    using NodeIDPair = std::pair<juce::AudioProcessorGraph::NodeID, juce::AudioProcessorGraph::NodeID>;
    std::map<NodeIDPair, std::vector<CandidateEdge>> groups;
    for (auto& e : candidates) {
        groups[{e.srcNodeID, e.dstNodeID}].push_back(e);
    }

    for (auto& [pair, edges] : groups) {
        auto [srcNodeID, dstNodeID] = pair;
        auto* srcNode = mainProcessorGraph.getNodeForId(srcNodeID);
        auto* dstNode = mainProcessorGraph.getNodeForId(dstNodeID);
        if (!srcNode || !dstNode)
            continue;

        auto* srcModule = dynamic_cast<ModuleBase*>(srcNode->getProcessor());
        auto* dstModule = dynamic_cast<ModuleBase*>(dstNode->getProcessor());
        if (!srcModule || !dstModule)
            continue;

        // Build a quick set of (srcCh, dstCh) edges in this group for collapse check
        std::set<std::pair<int, int>> edgeSet;
        for (auto& e : edges)
            edgeSet.insert({e.srcChannel, e.dstChannel});

        // Track which edges have been consumed by poly-bus collapse
        std::set<std::pair<int, int>> consumed;

        // Attempt poly-bus collapse: find source head channels
        for (auto& e : edges) {
            if (consumed.count({e.srcChannel, e.dstChannel}))
                continue;

            LogicalPort srcPort = srcModule->mapOutputChannel(e.srcChannel);
            LogicalPort dstPort = dstModule->mapInputChannel(e.dstChannel);

            if (srcPort.isPolyGroupHead && dstPort.isPolyGroupHead) {
                int Ns = srcPort.polyVoiceSpan;
                int Nd = dstPort.polyVoiceSpan;

                // A mono modulator broadcast across a per-voice mod-CV fan leaves one source channel
                // for all N destinations, so its edges are (Hs, Hd+i) rather than (Hs+i, Hd+i).
                // Collapse it too, otherwise it renders as N wires stacked on the same two jacks.
                const bool isBroadcast = (Ns == 1 && Nd > 1 && dstPort.role == PortRole::ModCV);
                const int srcStride = isBroadcast ? 0 : 1;

                if (isBroadcast || (Ns == Nd && Ns > 1)) {
                    int N = isBroadcast ? Nd : Ns;
                    int Hs = e.srcChannel;
                    int Hd = e.dstChannel;
                    // Check all N edges (Hs + i*srcStride, Hd+i) are present
                    bool complete = true;
                    for (int i = 0; i < N; ++i) {
                        if (!edgeSet.count({Hs + i * srcStride, Hd + i})) {
                            complete = false;
                            break;
                        }
                    }
                    if (complete) {
                        // Emit one PolyBus routing and consume all N edges
                        ModulationRouting r;
                        r.kind = RoutingKind::PolyBus;
                        r.sourceNodeID = srcNodeID;
                        r.sourceChannelIndex = Hs;
                        r.sourceVisibleJack = srcPort.visibleJackIndex;
                        r.destNodeID = dstNodeID;
                        r.destChannelIndex = Hd;
                        r.destVisibleJack = dstPort.visibleJackIndex;
                        r.voiceCount = N;
                        r.hasSource = true;
                        r.hasDest = true;
                        r.amount = 1.0f;
                        r.isBypassed = false;
                        r.role = dstPort.role; // Pitch, Gate, or ModCV depending on dest fan type
                        float peak = readVisualPeak(srcModule->getVisualBuffer());
                        r.modSignalPeak = peak;
                        r.modSignalValue = readVisualNow(srcModule->getVisualBuffer());
                        routings.push_back(r);
                        for (int i = 0; i < N; ++i)
                            consumed.insert({Hs + i * srcStride, Hd + i});
                    }
                }
            }
        }

        // Remaining (non-collapsed) edges become DirectCV routings
        for (auto& e : edges) {
            if (consumed.count({e.srcChannel, e.dstChannel}))
                continue;

            LogicalPort srcPort = srcModule->mapOutputChannel(e.srcChannel);
            LogicalPort dstPort = dstModule->mapInputChannel(e.dstChannel);

            ModulationRouting r;
            r.kind = RoutingKind::DirectCV;
            r.sourceNodeID = srcNodeID;
            r.sourceChannelIndex = e.srcChannel;
            r.sourceVisibleJack = srcPort.visibleJackIndex;
            r.destNodeID = dstNodeID;
            r.destChannelIndex = e.dstChannel;
            r.destVisibleJack = dstPort.visibleJackIndex;
            r.voiceCount = 1;
            r.hasSource = true;
            r.hasDest = true;
            r.amount = 1.0f;
            r.isBypassed = false;
            r.role = dstPort.role; // Pitch, Gate, or ModCV depending on dest port type
            float peak = readVisualPeak(srcModule->getVisualBuffer());
            r.modSignalPeak = peak;
            r.modSignalValue = readVisualNow(srcModule->getVisualBuffer());
            routings.push_back(r);
        }
    }

    return routings;
}

std::vector<AudioEngine::ModRoutingInfo> AudioEngine::getActiveModRoutings() const {
    std::vector<ModRoutingInfo> routings;
    for (const auto& r : getModulationRoutings()) {
        // Only AttenuverterChain routings are exposed to the ModMatrix
        if (r.kind != RoutingKind::AttenuverterChain)
            continue;
        ModRoutingInfo info;
        info.attenuverterNodeID = r.attenuverterNodeID;
        info.sourceNodeID = r.sourceNodeID;
        info.sourceChannelIndex = r.hasSource ? r.sourceChannelIndex : 0;
        info.destNodeID = r.destNodeID;
        info.destChannelIndex = r.destChannelIndex;
        info.isBypassed = r.isBypassed;
        routings.push_back(info);
    }
    return routings;
}

std::vector<AudioEngine::ModulationDisplayInfo> AudioEngine::getModulationDisplayInfo() const {
    return getModulationDisplayInfo(getModulationRoutings());
}

std::vector<AudioEngine::ModulationDisplayInfo>
AudioEngine::getModulationDisplayInfo(const std::vector<ModulationRouting>& allRoutings) const {
    std::vector<ModulationDisplayInfo> result;

    // Whether the routing's source swings both sides of centre (LFO) or only rises from
    // rest (an envelope) -- read straight off the live source module, cheap enough for the 30 Hz
    // message-thread poll this feeds (two params at most, this call plus the attenuverter's own).
    // Defaults true (unresolved source, e.g. a dangling routing) so a missing source still bands
    // like the historically-assumed bipolar case.
    auto sourceBipolarFor = [this](const ModulationRouting& r) -> bool {
        if (!r.hasSource)
            return true;
        auto* node = mainProcessorGraph.getNodeForId(r.sourceNodeID);
        if (auto* mb = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr) {
            if (auto* macros = dynamic_cast<MacroControlModule*>(mb)) // each Macros knob has its own polarity
                return macros->isModSourceBipolarAt(r.sourceChannelIndex);
            return mb->isModSourceBipolar();
        }
        return true;
    };

    // The attenuverter's own "amount" (-1..1); read here rather than in getModulationRoutings
    // (whose loop is at the function-size ratchet's ceiling) since this is the only caller that
    // needs it as a display value.
    auto attenuverterAmount = [this](juce::AudioProcessorGraph::NodeID attenuverterNodeID) -> float {
        auto* node = mainProcessorGraph.getNodeForId(attenuverterNodeID);
        if (node == nullptr)
            return 1.0f;
        if (auto* p = dynamic_cast<juce::AudioParameterFloat*>(findParameterByID(node->getProcessor(), "amount")))
            return p->get();
        return 1.0f;
    };

    // Attenuverter routings first (as before)
    for (const auto& r : allRoutings) {
        if (r.kind != RoutingKind::AttenuverterChain)
            continue;
        if (!r.hasDest)
            continue;
        ModulationDisplayInfo info;
        info.attenuverterNodeID = r.attenuverterNodeID;
        info.destNodeID = r.destNodeID;
        info.destChannelIndex = r.destChannelIndex;
        info.modSignalValue = r.modSignalValue;
        info.modSignalPeak = r.modSignalPeak;
        info.isBypassed = r.isBypassed;
        info.amount = attenuverterAmount(r.attenuverterNodeID);
        info.sourceBipolar = sourceBipolarFor(r);
        result.push_back(info);
    }

    // DirectCV and PolyBus routings after — only emit display info for ModCV role
    // (Pitch/Gate poly-bus routings are signal distribution, not parameter modulation,
    //  so they must not produce knob-ring display info).
    std::optional<synth::ConnectionIndex> portCables; // built only when a cable leaves a Macro port
    for (const auto& r : allRoutings) {
        if (r.kind != RoutingKind::DirectCV && r.kind != RoutingKind::PolyBus)
            continue;
        if (!r.hasDest)
            continue;
        if (r.role != PortRole::ModCV)
            continue;
        ModulationDisplayInfo info;
        // attenuverterNodeID left default-constructed (invalid) for direct/poly routings
        info.sourceNodeID = r.sourceNodeID;
        info.destNodeID = r.destNodeID;
        info.destChannelIndex = r.destChannelIndex;
        info.modSignalValue = r.modSignalValue;
        info.modSignalPeak = r.modSignalPeak;
        info.isBypassed = false;
        info.amount = r.amount; // 1.0 -- DirectCV/PolyBus have no attenuverter to attenuate with
        info.sourceBipolar = sourceBipolarFor(r);
        synth::readBehindPort(mainProcessorGraph, portCables, r, result, info);
        result.push_back(info);
    }

    return result;
}

// The values a ring draws, from the same atomics getModulationRoutings reads: an attenuverter's last reading, or a
// direct modulator's latest sample (and peak) from its visual ring -- the module behind the Macro port when the cable
// leaves one, which may be an attenuverter. Structure (amount, polarity, which routings exist)
// is the 30 Hz rebuild's.
void AudioEngine::refreshModulationDisplayValues(std::vector<ModulationDisplayInfo>& infos) const {
    for (auto& info : infos) {
        auto id = info.attenuverterNodeID;
        if (id.uid == 0)
            id = info.readingNodeID.uid != 0 ? info.readingNodeID : info.sourceNodeID;
        auto* node = mainProcessorGraph.getNodeForId(id);
        auto* source = node != nullptr ? dynamic_cast<ModuleBase*>(node->getProcessor()) : nullptr;
        if (const auto* atten = dynamic_cast<AttenuverterModule*>(source)) {
            info.modSignalValue = atten->getLastModValue();
            info.modSignalPeak = atten->getLastOutputPeak();
        } else if (const auto* buffer = source != nullptr ? source->getVisualBuffer() : nullptr) {
            info.modSignalValue = buffer->latest();
            info.modSignalPeak = buffer->peakAbs();
        }
    }
}

juce::AudioProcessorGraph::NodeID AudioEngine::addModRouting(juce::AudioProcessorGraph::NodeID sourceNodeID,
                                                             int sourceChannelIndex,
                                                             juce::AudioProcessorGraph::NodeID destNodeID,
                                                             int destChannelIndex) {
    auto attenuverterNode = mainProcessorGraph.addNode(std::make_unique<AttenuverterModule>());
    if (attenuverterNode == nullptr)
        return {};
    if (auto* param = dynamic_cast<juce::AudioParameterFloat*>(attenuverterNode->getProcessor()->getParameters()[1]))
        param->setValueNotifyingHost(param->convertTo0to1(1.0f));
    mainProcessorGraph.addConnection({{sourceNodeID, sourceChannelIndex}, {attenuverterNode->nodeID, 0}});
    mainProcessorGraph.addConnection({{attenuverterNode->nodeID, 0}, {destNodeID, destChannelIndex}});
    return attenuverterNode->nodeID;
}

void AudioEngine::addEmptyModRouting() { mainProcessorGraph.addNode(std::make_unique<AttenuverterModule>()); }

void AudioEngine::removeModRouting(juce::AudioProcessorGraph::NodeID attenuverterNodeID) {
    mainProcessorGraph.removeNode(attenuverterNodeID);
    releaseUnconnectedHostedModSlots();
}

// A modulation slot (hosted plugin parameter, Drum Kit pad knob) lives as long as a cable reaches its channel. Removing
// the last one frees the slot and puts the parameter back at its resting value; this sweep is what notices, whichever
// path removed it.
void AudioEngine::releaseUnconnectedHostedModSlots() {
    std::vector<juce::AudioProcessorGraph::Connection> connections;
    bool connectionsRead = false;
    for (auto* node : mainProcessorGraph.getNodes()) {
        auto* module = dynamic_cast<synth::ModSlotHost*>(node->getProcessor());
        auto* base = dynamic_cast<ModuleBase*>(node->getProcessor());
        if (module == nullptr || base == nullptr || base->getModulationTargets().empty())
            continue;
        if (!std::exchange(connectionsRead, true))
            connections = mainProcessorGraph.getConnections();
        const auto id = node->nodeID;
        module->releaseUnconnectedModSlots([&connections, id](int channel) {
            return std::any_of(connections.begin(), connections.end(), [id, channel](const auto& c) {
                return c.destination.nodeID == id && c.destination.channelIndex == channel;
            });
        });
    }
}

void AudioEngine::toggleModBypass(juce::AudioProcessorGraph::NodeID attenuverterNodeID) {
    if (auto* node = mainProcessorGraph.getNodeForId(attenuverterNodeID)) {
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor())) {
            module->setBypassed(!module->isBypassed());
        }
    }
}

bool AudioEngine::isModBypassed(juce::AudioProcessorGraph::NodeID attenuverterNodeID) const {
    if (auto* node = mainProcessorGraph.getNodeForId(attenuverterNodeID)) {
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor())) {
            return module->isBypassed();
        }
    }
    return false;
}

// Renumbers every module; with `only`, just those nodes take their (whole-graph) numbered name and the rest keep
// theirs.
void AudioEngine::updateModuleNames(const std::set<juce::AudioProcessorGraph::NodeID>* only) {
    // Two passes: the total per base type has to be known BEFORE any name is assigned, so a lone
    // instance can be told apart from one that genuinely needs disambiguating. Assigning
    // "<Type> 1" to a module that is the only one of its kind is a spurious rename with no
    // disambiguating purpose — worse, this pass runs incidentally (ModMatrixComponent's node-count
    // watchdog, replaceModule's "Refresh UI" step) on graph changes that never added or removed a
    // module the user thinks of as such (a macro's own inlet/outlet port splice on group/ungroup),
    // so a bare "Oscillator" would otherwise pick up a needless "1" the first time any of that
    // incidentally fires, then keep it forever after (recomputed the same way every time).
    const auto inScope = [only](const juce::AudioProcessorGraph::Node& node) {
        return only == nullptr || only->count(node.nodeID) > 0;
    };
    struct Nameable {
        ModuleBase* module;
        juce::String baseName;
        bool inScope;
    };
    std::vector<Nameable> nameable;
    std::map<juce::String, int> typeCounts;
    std::map<juce::String, int> hostedOrdinals;
    for (auto* node : mainProcessorGraph.getNodes()) {
        if (auto* module = dynamic_cast<ModuleBase*>(node->getProcessor())) {
            if (module->getModuleType() == ModuleType::ExternalMidi)
                continue; // Do not rename External MIDI modules as their name matches the device name

            if (auto* hosted = dynamic_cast<synth::HostedPluginModule*>(module)) {
                // Numbered by the plugin it hosts, not by the "Hosted Plugin" type: two Divas are "Diva" and
                // "Diva 2" (the first stays bare), a Diva and a Serum are both bare.
                const int ordinal = ++hostedOrdinals[hosted->getPluginName()];
                if (inScope(*node))
                    hosted->setInstanceOrdinal(ordinal);
                continue;
            }
            juce::String baseName = module->getName();
            int lastSpace = baseName.lastIndexOf(" ");
            if (lastSpace != -1 && baseName.substring(lastSpace + 1).containsOnly("0123456789"))
                baseName = baseName.substring(0, lastSpace);
            if (baseName.startsWith("Attenuverter"))
                baseName = "Mod Slot";
            ++typeCounts[baseName];
            nameable.push_back({module, baseName, inScope(*node)});
        }
    }

    // A module outside the scope keeps its name, so its number is taken: the scoped ones get the lowest free ones.
    std::map<juce::String, std::set<int>> taken;
    for (auto& [module, baseName, scoped] : nameable)
        if (!scoped)
            taken[baseName].insert(module->getName().getTrailingIntValue());
    std::map<juce::String, int> indices;
    for (auto& [module, baseName, scoped] : nameable) {
        if (!scoped)
            continue;
        if (typeCounts[baseName] <= 1) {
            module->setModuleName(baseName); // the only one of its kind — no number needed
            continue;
        }
        int& index = indices[baseName];
        while (taken[baseName].count(++index) > 0) {
        }
        module->setModuleName(baseName + " " + juce::String(index));
    }
}
