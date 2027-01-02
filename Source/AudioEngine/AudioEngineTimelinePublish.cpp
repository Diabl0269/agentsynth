// Concern: transport/timeline publish — handing a TimelineDoc to the audio thread (publishTimeline) and the mixer solo
// gate it keeps honest.

#include "AudioEngine.h"
#include "AudioEngine/CanvasMidiSources.h"
#include "AudioEngine/DirectOutBus.h"
#include "AudioEngine/DrumKitClipLinks.h"
#include "AudioEngine/OscillatorSleepProof.h"
#include "AudioEngine/SamplerMidiWiring.h"
#include "AudioEngine/SidechainConnections.h"
#include "AudioEngine/StereoDownMix.h"
#include "AudioEngine/TimelineAudition.h"
#include "MacroSnapshotLatch.h"
#include "Mixer/SoloAudibleSet.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Timeline/AutomationBinding.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <map>

namespace {
// The canvas modules some track uses as its MIDI input, armed or not: the header's input dot watches them too.
std::vector<juce::String> canvasMidiInputs(const synth::TimelineDoc& doc) {
    std::vector<juce::String> uuids;
    for (const auto& track : doc.getTracks())
        if (const auto uuid = synth::canvasMidiSourceUuid(track.midiInputId); uuid.isNotEmpty())
            uuids.push_back(uuid);
    return uuids;
}
} // namespace

// Builds the snapshot, resolves every automation lane against the CURRENT graph, and publishes the
// snapshot FIRST and the binding table SECOND — that order is what makes a table's snapshot pointer
// at most one publish behind the snapshot exchange (see AutomationApplier.h's lifetime argument).
//
// Callers MUST re-call this after any graph change that adds, removes or replaces nodes (undo /
// redo, patch apply, preset load, a module delete): bindings are resolved once, here, and a stale
// table keeps automating the nodes it already resolved — safe, because each binding holds a
// refcounted Node::Ptr, but a node added since the last publish is not automated until the next one.
// Re-calling it with an unchanged doc is cheap and always correct.
void AudioEngine::publishTimeline(const synth::TimelineDoc& doc) {
    // Every graph change already has to reach this call
    // (docs/architecture/app-wiring.md#app-wiring--who-owns-the-timeline-and-every-hook-that-keeps-it-in-step), which
    // makes it the one place the mixer's soloed-strip count can be kept honest: a deleted, replaced or undone soloed
    // strip must never leave the whole mix gated silent.
    refreshSoloGate();
    refreshMacroSnapshots(); // before the lanes are bound: a member's share of its macro's map has lane stamps too
    refreshSidechainKeys();
    refreshNormalling();
    refreshMidiWiring();
    midiInputSources_.canvas().setWanted(canvasMidiInputs(doc), mainProcessorGraph, [this] { drainAudioCallbacks(); });
    refreshAudioInputGate();
    refreshFrozenTracks(doc);
    refreshOutputRouting();

    // The bar length sizes a drum clip's swing steps (TimelineSnapshot::buildFrom). It comes from the requested time
    // signature, not the audio-side snapshot, which lags a tick and never moves without a device.
    const auto& requested = transport.getDocumentState();
    const double beatsPerBar = static_cast<double>(requested.timeSigNumerator) * 4.0 /
                               static_cast<double>(std::max(1, requested.timeSigDenominator));
    drumKitTracks_ = synth::tracksPlayingDrumKits(mainProcessorGraph);
    const auto build = [this, beatsPerBar](const synth::TimelineDoc& played) {
        return synth::TimelineSnapshot::buildFrom(
            played, beatsPerBar > 0.0 ? beatsPerBar : 4.0, [this] { return getAudioInputInfo(); },
            &transport.getTempoMap(), [this](const juce::String& uuid) { return drumKitTracks_.count(uuid) != 0; });
    };
    auto snapshot = synth::snapshotWithAudition(build(doc), doc, timelineAudition_, build);

    // The snapshot's address is stable across the move into publish() (unique_ptr moves the
    // pointer, not the object), so the binding table can point at it before it is handed over.
    const synth::TimelineSnapshot* snapshotPtr = snapshot.get();

    auto table = std::make_unique<synth::AutomationBindingTable>();
    table->snapshot = snapshotPtr;

    if (snapshotPtr != nullptr && !snapshotPtr->lanes.empty()) {
        // uuid -> node, built once: resolving lane-by-lane against getNodes() would be
        // O(lanes * nodes) on a doc that can carry hundreds of lanes.
        std::map<juce::String, juce::AudioProcessorGraph::Node*> nodesByUuid;
        for (auto* node : mainProcessorGraph.getNodes()) {
            if (node == nullptr)
                continue;
            const juce::String uuid = node->properties["uuid"].toString();
            if (uuid.isNotEmpty())
                nodesByUuid.emplace(uuid, node);
        }

        table->bindings.reserve(snapshotPtr->lanes.size());

        for (std::size_t laneIndex = 0; laneIndex < snapshotPtr->lanes.size(); ++laneIndex) {
            const auto& lane = snapshotPtr->lanes[laneIndex];
            if (lane.nodeUuid[0] == '\0' || lane.paramId[0] == '\0')
                continue; // never bound to anything — not orphaned, just unbound

            const auto found = nodesByUuid.find(juce::String(lane.nodeUuid));
            if (found == nodesByUuid.end())
                continue; // orphaned: the lane is retained in the doc but automates nothing

            // The shared resolver — exact id match on a hosted plugin's LIVE instance
            // parameter, a narrow legacy index fallback, or (for every non-plugin node) exactly the
            // findParameterByID this replaced. `resolved.orphaned` is the doc's business (surfaced by
            // TimelineReconciler, not decided here); the binding build only cares whether something
            // came back to write into.
            const auto resolved = synth::resolveLaneParameter(found->second->getProcessor(), juce::String(lane.paramId),
                                                              lane.paramIndexHint);
            if (!resolved.resolved())
                continue; // the node exists but no longer has a safely-resolvable parameter

            synth::AutomationBindingTable::Binding binding;
            binding.laneIndex = static_cast<int>(laneIndex);
            binding.node = found->second; // refcounted — see AutomationApplier.h
            binding.param = resolved.rangedParam;
            binding.hostedParam = resolved.hostedParam;
            const juce::AudioProcessorParameter* const written =
                resolved.rangedParam != nullptr ? resolved.rangedParam : resolved.hostedParam;
            if (auto* snapshots = synth::snapshotsOf(found->second->getProcessor()); snapshots != nullptr) {
                binding.ownedByLane = snapshots->laneStampFor(*written);
                if (auto* share = snapshots->share())
                    binding.ownedByLaneInMacro = share->laneStampFor(*written);
            }
            binding.nodeID = found->second->nodeID; // identity for the UI feed's events
            table->bindings.push_back(std::move(binding));
        }
    }

    // The streamer is brought to THIS snapshot before it is published, so a clip the audio
    // thread is about to see either has a stream already opening or is one the streamer deliberately
    // declined (unresolvable, or past its pool cap) — never one it has not been told about. Runs on
    // the message thread and opens no files itself: it resolves refs and hands the resulting paths
    // to its prefetch thread.
    if (snapshotPtr != nullptr)
        clipStreamer_.syncToSnapshot(*snapshotPtr);

    // Snapshot FIRST, bindings SECOND. The whole coherence argument in AutomationApplier.h rests on
    // this order — do not reorder these two lines.
    timelineSnapshots.publish(std::move(snapshot));
    automationBindings_.publish(std::move(table));
}

namespace {
// Soloed strips in `graph`, treating `overrideNode` (if valid) as having solo state
// `overrideSoloed` instead of whatever its flag says right now.
int countSoloedStrips(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID overrideNode = {},
                      bool overrideSoloed = false) {
    int count = 0;
    for (auto* node : graph.getNodes()) {
        if (node == nullptr)
            continue;
        auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor());
        if (strip == nullptr)
            continue;
        const bool soloed = node->nodeID == overrideNode ? overrideSoloed : strip->isSoloed();
        if (soloed)
            ++count;
    }
    return count;
}

// Hand each strip the per-leg mask synth::computeSoloAudibleLegs worked out, OPEN BEFORE CLOSE.
// Pass 1 only ever ORs bits in, pass 2 assigns: a render pass landing between the two sees a
// strip momentarily MORE audible, never one wrongly silent. (A single pass would let strip A
// close its send leg a block before strip B's bus opens, which is audible as a dropout on every
// solo click.) See docs/mixer/sends-and-buses.md.
void publishSoloAudibleMasks(juce::AudioProcessorGraph& graph) {
    const auto masks = synth::computeSoloAudibleLegs(graph);
    for (int pass = 0; pass < 2; ++pass) {
        for (auto* node : graph.getNodes()) {
            if (node == nullptr)
                continue;
            auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor());
            if (strip == nullptr)
                continue;
            const auto found = masks.find(node->nodeID);
            const juce::uint32 mask = found != masks.end() ? found->second : ~0u;
            if (pass == 0)
                strip->orSoloAudibleMask(mask);
            else
                strip->setSoloAudibleMask(mask);
        }
    }
}

// Opens every leg of every strip. Used on the un-solo path BEFORE the flag drops, so the gate can
// never be seen closed against a mask that was computed while something was still soloed.
void openEverySoloAudibleMask(juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (node != nullptr)
            if (auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor()))
                strip->setSoloAudibleMask(~0u);
}
} // namespace

// The engine owns "how many ChannelStrips are soloed?". Recounted by scanning the graph —
// refreshSoloGate() runs inside publishTimeline(), which every graph change already has to call, so
// a deleted/replaced/undone soloed strip can never leave the mix stuck silent. Any path that changes
// the graph WITHOUT reaching publishTimeline (the plugin's setStateInformation) calls
// refreshSoloGate() itself. The audio thread reads the count once per render pass and publishes "any
// soloed?" to TransportService::setMixerSoloActiveForBlock.
//
// WHAT is silenced while the gate is closed is decided PER LEG, not per strip
// (docs/mixer/sends-and-buses.md): refreshSoloGate() also runs synth::computeSoloAudibleLegs() and
// hands each strip its own audible-leg mask, open-before-close, so soloing a send bus keeps its
// sources' SEND legs open while their dry main legs close, and soloing a source keeps the buses it
// feeds audible. The count itself stays a plain global "is anything soloed?" — that is still what
// MasterModule's Direct gate needs.
void AudioEngine::refreshSoloGate() {
    // Masks first, count second: while the count is still 0 the gate is open and the masks are not
    // consulted at all, so this order can never expose a half-published mask set.
    publishSoloAudibleMasks(mainProcessorGraph);
    soloedStripCount_.store(countSoloedStrips(mainProcessorGraph), std::memory_order_relaxed);
}

// Key-input connectivity. Runs here, beside the solo recount, for the synchronous graph
// replacements that reach publishTimeline, and from changeListenerCallback for every other topology
// change (a plain cable drag or unplug never reaches publishTimeline).
void AudioEngine::refreshSidechainKeys() { synth::publishSidechainConnections(mainProcessorGraph); }

// Runs where refreshSoloGate() does, and on the graph's own change broadcast: a paste, a new map or a regrouping on the
// canvas reaches no publishTimeline(). A project without a macro that has snapshots publishes nothing after the first
// time.
void AudioEngine::refreshMacroSnapshots() {
    auto latch = synth::linkMacroSnapshots(mainProcessorGraph);
    if (latch->maps.empty() && !hasMacroSnapshots_)
        return;
    hasMacroSnapshots_ = !latch->maps.empty();
    macroSnapshots_.publish(std::move(latch));
}

// Runs at the same three call sites as refreshNormalling() (publishTimeline, the plugin's setStateInformation, and
// the graph's own change broadcast) because a plain canvas cable drag reaches neither of the first two. Opening a
// project is covered earlier still: applyJSONToGraph publishes the wiring itself, under the callback lock.
void AudioEngine::refreshMidiWiring() { synth::publishSamplerMidiWiring(mainProcessorGraph); }

// A track's clips carry the hits a Drum Kit's knobs may add only when the track plays one, so a cable that changes that
// needs a new snapshot, and only the owner of the doc can publish it.
void AudioEngine::askForTimelineWhenDrumKitTracksChange() {
    if (onDrumKitTracksChanged && synth::tracksPlayingDrumKits(mainProcessorGraph) != drumKitTracks_)
        onDrumKitTracksChanged();
}

namespace {
// True iff `nodeId`'s raw ch0 has an incoming connection and `rightChannel` does not. Shared by
// the Audio Output check and the per-module Dual I/O check below -- same "Left patched, Right
// not" test, just against a different node and a different right-channel index. A silent source
// on Right does not count as patching it, or its zeros would replace the Left that Right borrows.
bool leftPatchedRightNot(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId, int rightChannel,
                         const std::set<juce::AudioProcessorGraph::NodeID>& silentSources) {
    bool leftConnected = false;
    bool rightConnected = false;
    for (const auto& connection : graph.getConnections()) {
        if (connection.destination.nodeID != nodeId)
            continue;
        if (connection.destination.channelIndex == 0)
            leftConnected = true;
        else if (connection.destination.channelIndex == rightChannel &&
                 silentSources.count(connection.source.nodeID) == 0)
            rightConnected = true;
    }
    return leftConnected && !rightConnected;
}

// True iff more than two voices of one source land on `nodeId`'s raw ch0: a poly voice fan summed onto that leg.
bool leftTakesSummedFan(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID nodeId) {
    std::map<juce::uint32, int> voicesBySource;
    for (const auto& connection : graph.getConnections())
        if (connection.destination.nodeID == nodeId && connection.destination.channelIndex == 0 &&
            !connection.source.isMIDI() && ++voicesBySource[connection.source.nodeID.uid] > 2)
            return true;
    return false;
}
} // namespace

// Render-time L->R normalling (see docs/architecture/audio-engine.md#normalling-fro324 and
// docs/modules/fx-modules.md#stereo-io-dual-io-toggle). Called from three places: here, beside the
// solo/sidechain recounts, for every graph-replacing publish (undo/redo, preset load); from the
// plugin's setStateInformation (same reasoning as refreshSoloGate() there); and from
// AudioEngine::changeListenerCallback on the graph's own topology broadcast
// (AudioEngineDeviceLifecycle.cpp) -- a PLAIN canvas cable drag or unplug reaches neither of the
// first two (MainComponent::reconcileTimelineBindingsOnly() deliberately never publishes), so
// without that third call site a freshly-patched Right would sit behind a stale "normalled" flag
// and renderNextBlock would overwrite it with a copy of Left. Two independent scans, neither of
// which ever adds, removes or alters a graph edge:
//
//   * Audio Output: normalled iff the graph declares >= 2 output channels (a multichannel output
//     past the first pair never normals) AND the bare AudioGraphIOProcessor
//     sink has an incoming connection on raw ch0 and none on raw ch1.
//   * Every ModuleBase with a genuine stereo AUDIO input pair (hasStereoAudioInputPair()) that is
//     currently split (isDualIO()): normalled iff its own raw ch0 is patched and its
//     rightAudioLegChannel() is not. A collapsed (non-Dual) jack is skipped -- a mono cable already
//     fans onto both raw legs, and an old project's Left-only chain keeps its sound -- unless the
//     module says so (normalsRightWhenJoined) or, for the FX layout (Right on ch1), a poly voice
//     fan sums onto its Left alone (GraphEditor::resolvePolyLink).
void AudioEngine::refreshNormalling() {
    using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
    const auto silentSources = synth::findSilentSources(mainProcessorGraph);

    bool outputNormalled = false;
    if (mainProcessorGraph.getTotalNumOutputChannels() >= 2) {
        for (auto* node : mainProcessorGraph.getNodes()) {
            if (node == nullptr)
                continue;
            auto* io = dynamic_cast<IOProcessor*>(node->getProcessor());
            if (io == nullptr || io->getType() != IOProcessor::audioOutputNode)
                continue;
            outputNormalled = leftPatchedRightNot(mainProcessorGraph, node->nodeID, 1, silentSources);
            break; // Audio Output is a singleton -- see GraphEditorDragDrop.cpp's own note.
        }
    }
    outputRightNormalledFromLeft_.store(outputNormalled, std::memory_order_relaxed);

    for (auto* node : mainProcessorGraph.getNodes()) {
        if (node == nullptr)
            continue;
        auto* mb = dynamic_cast<ModuleBase*>(node->getProcessor());
        const bool joinedNormals =
            mb != nullptr && (mb->normalsRightWhenJoined() ||
                              (!mb->hasSplitBlockStereo() && leftTakesSummedFan(mainProcessorGraph, node->nodeID)));
        if (mb == nullptr || !mb->hasStereoAudioInputPair() || (!mb->isDualIO() && !joinedNormals)) {
            if (mb != nullptr)
                mb->setNormalLeftToRight(false);
            continue;
        }
        const int right = mb->rightAudioLegChannel();
        mb->setNormalLeftToRight(right > 0 &&
                                 leftPatchedRightNot(mainProcessorGraph, node->nodeID, right, silentSources));
    }

    // Stereo pair into a mono input averages at -6 dB (docs/architecture/audio-engine.md#stereo-down-mix-fro326).
    // Rides this function so it gets the same three triggers; it runs before the module's own
    // processBlock body, so a Dual I/O Left fed by a pair is halved before Right borrows it.
    synth::publishStereoDownMix(mainProcessorGraph);
    // Which Oscillators no one can hear while their envelopes rest (docs/architecture/audio-engine.md#oscillator-sleep)
    // is a property of the cables, so it rides the same triggers.
    synth::publishOscillatorSleepCones(mainProcessorGraph);
    silentSourcesSignature_ = synth::silentSourcesSignature(mainProcessorGraph);
}

// A knob or bypass click on a source is a parameter write, which no graph broadcast reports, so the
// silence the two scans above depend on is polled. The signature never reads the connection list.
void AudioEngine::timerCallback() {
    logFirstMidiMessages();
    // A stop that no start follows within about half a second is a real stop, so the deferred release happens now.
    if (graphReleasePending_ && ++pendingReleaseTicks_ >= kPendingReleaseTicks)
        flushPendingGraphRelease();
    if (synth::silentSourcesSignature(mainProcessorGraph) != silentSourcesSignature_)
        refreshNormalling();
    synth::collectOscillatorSleepCones(mainProcessorGraph); // a replaced cone keeps removed nodes alive until here
    directOuts_->tick();
    openOutputsTheStripsChose();
    if (currentOutputRoutingSignature() != outputRoutingSignature_)
        refreshOutputRouting();
}

// The one call a UI should make: it flips the strip's own flag and recounts, ordered so no render
// pass ever sees the gate closed with nothing soloed. Returns false when `node` is not a Channel
// Strip in this graph. Not undoable and not a parameter write, by design
// (docs/mixer/mixer.md#solo-is-a-render-time-gate).
bool AudioEngine::setChannelStripSoloed(juce::AudioProcessorGraph::NodeID nodeId, bool soloed) {
    auto* node = mainProcessorGraph.getNodeForId(nodeId);
    auto* strip = node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
    if (strip == nullptr)
        return false;

    // Ordered so no render pass sees "gate closed, nothing soloed" (every strip silent for a
    // block): soloing raises the strip's flag BEFORE the count; un-soloing drops the count first.
    if (soloed) {
        strip->setSoloed(true);
        refreshSoloGate();
    } else {
        openEverySoloAudibleMask(mainProcessorGraph);
        soloedStripCount_.store(countSoloedStrips(mainProcessorGraph, nodeId, false), std::memory_order_relaxed);
        strip->setSoloed(false);
        refreshSoloGate(); // re-close whatever is still gated by any OTHER soloed strip
    }
    return true;
}
