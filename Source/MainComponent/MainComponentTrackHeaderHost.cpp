// MainComponentTrackHeaderHost.cpp — the synth::ui::TrackHeaderHost callback surface:
// available Track-In binding candidates, plugin automation-lane options, MIDI destination
// options, and note audition. This is the query/binding half of track-header support; track and
// channel *creation* lives in MainComponentTrackCreation.cpp. MainComponent is declared in
// MainComponent.h; the rest of its implementation lives in the sibling MainComponent*.cpp units
// next to this one.
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/CanvasMidiSources.h"
#include "AudioEngine/MidiInputChoices.h"
#include "AudioEngine/ModuleTitle.h"
#include "MainComponent.h"
#include "MainComponentInternal.h"
#include "Mixer/ChannelFlows/ChannelFlows.h" // findMidiNodesReachedFrom, isMacroPortNode
#include "Mixer/MixerSends/MixerSends.h"     // synth::describeSendSlotLabel, ChannelStripModule send-slot lane options
#include "Modules/ChannelStripModule.h"
#include "Modules/TimelineMidiSourceModule.h" // auditionTrackNote pushes into the bound Track In node
#include "Plugin/Hosting/HostedPluginModule.h"
#include "TestMode/AutomationHiding.h"
#include "Timeline/AutomationBinding.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModulationNameParts.h"
#include "UI/Graph/PolyChain/PolyChainController.h"
#include "UI/Timeline/AutomationLanes/Modulators/LfoCurveAccess.h"
#include "UI/Timeline/TimelineRoutingPane/MidiInputState.h"
#include "UI/Timeline/TrackActivityDot.h"
#include <map>
#include <set>

namespace {

// Human-readable identity for a graph node: its card title (synth::moduleTitle), the binding chip's base
// label and the re-bind and MIDI-destination menus' starting point. Appending "#id" unconditionally was
// itself the source of founder confusion (a chip reading "Track In #16" reads like a module name, not a
// binding), and the id means nothing outside a menu actually showing two same-named candidates at once.
// getAvailableTrackInNodes (below) is where that disambiguation happens, over the option list it is
// building, never here, and never on the chip.
juce::String describeNodeForBinding(juce::AudioProcessorGraph::Node* node) {
    if (node == nullptr || node->getProcessor() == nullptr)
        return {};
    return synth::moduleTitle(*node);
}

// The timeline's "Add lane..." lane choices for a hosted plugin's own parameters,
// which have no ModuleComponent knob to right-click (the plugin has its own editor; see
// docs/modules/modulation.md#hosted-plugin-parameters-as-automation-lanes's Hosted Plugin table).
// Every live HostedPluginModule with a published instance offers every parameter that doesn't
// already have a lane; a bare or still-loading one offers nothing, same as it renders nothing
// elsewhere in the UI.
void collectHostedPluginLaneOptions(juce::AudioProcessorGraph& graph, const synth::TimelineDoc& timelineDoc,
                                    std::vector<synth::ui::TrackHeaderHost::PluginLaneOption>& options) {
    for (auto* node : graph.getNodes()) {
        if (node == nullptr)
            continue;
        auto* hosted = dynamic_cast<synth::HostedPluginModule*>(node->getProcessor());
        if (hosted == nullptr || !hosted->hasInstance())
            continue;

        const juce::String uuid = node->properties["uuid"].toString();
        if (uuid.isEmpty())
            continue; // ensure-uuid runs at automate time, same as automateParameter() — nothing to offer yet

        const juce::String moduleLabel = describeNodeForBinding(node);
        for (const auto& param : hosted->getInstanceParameters()) {
            if (timelineDoc.getLaneForParam(uuid, param.paramId) != nullptr)
                continue; // already automated
            synth::ui::TrackHeaderHost::PluginLaneOption option;
            option.nodeUuid = uuid;
            option.paramId = param.paramId;
            option.paramIndex = param.index;
            option.label = moduleLabel + juce::String::fromUTF8(" \xC2\xB7 ") + param.displayName;
            option.moduleTitle = moduleLabel;
            option.parameterName = param.displayName;
            options.push_back(std::move(option));
        }
    }
}

// The same "Add lane..." surface, for every ACTIVE, not-yet-automated send slot on every
// ChannelStripModule in the graph — a send level has no ModuleComponent knob either (Channel Strip
// is internal-only/hidden, docs/modules/modules.md#channel-strip-module-mixer-channel-hidden), so
// this is its only lane-creation entry point, same reasoning as the hosted-plugin case above.
// Inactive slots are never offered (docs/mixer/sends-and-buses.md#the-send-and-bus-ui). The label
// mirrors the send knob's own accessible title (synth::describeSendSlotLabel), so the picker
// entry and the knob it automates always read the same "Send to <target>" / "Send N (no target)".
void collectChannelStripSendLaneOptions(juce::AudioProcessorGraph& graph, const synth::MacroSet& macros,
                                        const synth::TimelineDoc& timelineDoc,
                                        std::vector<synth::ui::TrackHeaderHost::PluginLaneOption>& options) {
    for (auto* node : graph.getNodes()) {
        if (node == nullptr)
            continue;
        auto* strip = dynamic_cast<ChannelStripModule*>(node->getProcessor());
        if (strip == nullptr)
            continue;

        const juce::String uuid = node->properties["uuid"].toString();
        if (uuid.isEmpty())
            continue; // ensure-uuid runs at automate time — nothing to offer yet

        for (int slot = 0; slot < ChannelStripModule::kMaxSends; ++slot) {
            if (!strip->isSendActive(slot))
                continue;
            // A send's pan is automatable the same way its level is.
            const juce::String slotLabel = synth::describeSendSlotLabel(graph, &macros, node->nodeID, slot);
            const std::pair<juce::String, juce::String> params[] = {
                {ChannelStripModule::getSendLevelParameterId(slot), slotLabel},
                {ChannelStripModule::getSendPanParameterId(slot), slotLabel + " (pan)"}};
            for (const auto& [paramId, label] : params) {
                if (timelineDoc.getLaneForParam(uuid, paramId) != nullptr)
                    continue; // already automated
                synth::ui::TrackHeaderHost::PluginLaneOption option;
                option.nodeUuid = uuid;
                option.paramId = paramId;
                option.paramIndex = -1; // unused for a plain RangedAudioParameter
                option.label = label;
                option.moduleTitle = synth::moduleTitle(*node);
                option.parameterName = label;
                options.push_back(std::move(option));
            }
        }
    }
}

} // namespace

// ---- TrackHeaderHost ----

std::vector<synth::ui::TrackHeaderHost::BindingOption>
MainComponent::getAvailableTrackInNodes(synth::TrackId forTrack) {
    std::vector<BindingOption> options;
    // A Track In node feeds exactly one track, so anything another track already claims is off the
    // menu. This track's own current binding stays on it (ticked), so the menu always shows where
    // it points today.
    std::set<juce::String> claimedByOtherTracks;
    for (const auto& track : timelineDoc.getTracks())
        if (!(track.id == forTrack) && track.bindingUuid.isNotEmpty())
            claimedByOtherTracks.insert(track.bindingUuid);

    // Which NODE TYPE can feed this track depends on the track's kind — a MIDI track wants a
    // Track In, an audio track wants a Track Audio. Offering the wrong one would let a user bind a
    // track to a node that structurally cannot play it (the modules match on kind as well as uuid,
    // so the result would be a track that silently plays nothing).
    const auto* track = timelineDoc.getTrack(forTrack);
    const ModuleType wantedType = (track != nullptr && track->kind == synth::TrackKind::Audio)
                                      ? ModuleType::TimelineAudioSource
                                      : ModuleType::TimelineMidiSource;

    std::vector<juce::AudioProcessorGraph::Node*> candidates;
    for (auto* node : audioEngine.getGraph().getNodes()) {
        if (node == nullptr)
            continue;
        auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
        if (module == nullptr || module->getModuleType() != wantedType)
            continue;

        const juce::String uuid = node->properties["uuid"].toString();
        if (uuid.isEmpty() || claimedByOtherTracks.count(uuid) > 0)
            continue;

        candidates.push_back(node);
    }

    // "#id" is disambiguation, not identity: an option earns the suffix only when some OTHER
    // candidate in this same menu carries the same plain name. Two passes because no candidate
    // knows it needs one until the whole list is known.
    std::map<juce::String, int> nameOccurrences;
    for (auto* node : candidates)
        ++nameOccurrences[describeNodeForBinding(node)];

    for (auto* node : candidates) {
        const juce::String uuid = node->properties["uuid"].toString();
        const juce::String name = describeNodeForBinding(node);
        const juce::String display =
            nameOccurrences[name] > 1 ? name + " #" + juce::String((int)node->nodeID.uid) : name;
        options.push_back({uuid, display});
    }
    return options;
}

juce::String MainComponent::getNodeDisplayName(const juce::String& uuid) {
    return describeNodeForBinding(findNodeByUuid(uuid));
}

// A lane's parameter name for the automation lane picker. Built-in paramIds read fine ("cutoff"),
// but a hosted plugin's are opaque (a VST3's are numbers), so resolve the live parameter through
// the lane binding's own rules (exact id, then index-hint rescue) and use its name.
juce::String MainComponent::getParameterDisplayName(const juce::String& uuid, const juce::String& paramId) {
    auto* node = findNodeByUuid(uuid);
    if (node == nullptr)
        return {};
    auto* processor = node->getProcessor();
    const int hint = synth::captureParamIndexHint(processor, paramId);
    const auto resolution = synth::resolveLaneParameter(processor, paramId, hint);
    if (auto* param = resolution.liveParameter())
        return synth::modParameterName(processor, *param);
    return {};
}

// A hosted plugin that has not loaded resolves nothing either, so it only counts once its instance says so.
bool MainComponent::isLaneControlGone(const juce::String& uuid, const juce::String& paramId) {
    auto* node = findNodeByUuid(uuid);
    if (node == nullptr)
        return false;
    auto* processor = node->getProcessor();
    const auto resolution =
        synth::resolveLaneParameter(processor, paramId, synth::captureParamIndexHint(processor, paramId));
    return !resolution.resolved() &&
           (resolution.orphaned || dynamic_cast<synth::HostedPluginModule*>(processor) == nullptr);
}

// A lane header's value readout. A lane stores values in the parameter's own units (a hosted
// parameter's are already 0..1), so a ranged parameter is normalised through its own range before
// asking it for its text -- the same text its knob shows.
juce::String MainComponent::getParameterValueText(const juce::String& uuid, const juce::String& paramId, double value) {
    auto* node = findNodeByUuid(uuid);
    if (node == nullptr)
        return {};
    auto* processor = node->getProcessor();
    const auto resolution =
        synth::resolveLaneParameter(processor, paramId, synth::captureParamIndexHint(processor, paramId));
    if (resolution.rangedParam != nullptr)
        return resolution.rangedParam->getText(resolution.rangedParam->convertTo0to1((float)value), 16);
    if (resolution.hostedParam != nullptr)
        return resolution.hostedParam->getText(juce::jlimit(0.0f, 1.0f, (float)value), 16);
    return {};
}

// The inverse of getParameterValueText: the parameter's own text-to-value gives a normalised value, which a ranged
// parameter's range turns back into the lane's units (a hosted parameter's lane values are already 0..1).
std::optional<double> MainComponent::getParameterValueFromText(const juce::String& uuid, const juce::String& paramId,
                                                               const juce::String& text) {
    auto* node = findNodeByUuid(uuid);
    if (node == nullptr)
        return std::nullopt;
    auto* processor = node->getProcessor();
    const auto resolution =
        synth::resolveLaneParameter(processor, paramId, synth::captureParamIndexHint(processor, paramId));
    if (resolution.rangedParam != nullptr)
        return (double)resolution.rangedParam->convertFrom0to1(resolution.rangedParam->getValueForText(text));
    if (resolution.hostedParam != nullptr)
        return (double)resolution.hostedParam->getValueForText(text);
    return std::nullopt;
}

void MainComponent::bindTrackTo(synth::TrackId track, const juce::String& uuid) {
    if (uuid.isEmpty())
        return;
    // A user gesture, so it goes on the undo stack (unlike reconciliation, which derives runtime
    // state and is deliberately not undoable).
    undoManager.recordTimelineChange(timelineDoc, [this, track, uuid] { timelineDoc.setTrackBinding(track, uuid); });
    // Derive the orphan flag against the live graph immediately, so the chip stops reading
    // "Missing" the moment the user picks a node rather than at the next graph change.
    reconcileTimelineAfterGraphChange();
}

void MainComponent::createAndBindTrackInNode(synth::TrackId track) {
    // Kind-aware for the same reason getAvailableTrackInNodes() is — the chip's "new node"
    // entry must create the node type the track can actually be fed by.
    const auto* existing = timelineDoc.getTrack(track);
    const bool wantsAudio = existing != nullptr && existing->kind == synth::TrackKind::Audio;

    undoManager.recordCombinedChange(audioEngine.getGraph(), timelineDoc, [this, track, wantsAudio] {
        const juce::String uuid = wantsAudio ? createTrackAudioNode() : createTrackInNode();
        if (uuid.isNotEmpty())
            timelineDoc.setTrackBinding(track, uuid);
    });
    reconcileTimelineAfterGraphChange();
}

void MainComponent::selectNodeInGraph(const juce::String& uuid) {
    if (auto* node = findNodeByUuid(uuid))
        graphEditor.selectModule(node->nodeID, /*additive=*/false);
}

// Combines two sources, each split into its own free function above so neither grows past
// a screen -- a hosted plugin's not-yet-automated instance parameters, and every ACTIVE,
// not-yet-automated ChannelStripModule send slot (inactive slots are never offered, see
// docs/mixer/sends-and-buses.md#the-send-and-bus-ui).
std::vector<synth::ui::TrackHeaderHost::PluginLaneOption> MainComponent::getAvailablePluginLaneOptions() const {
    std::vector<synth::ui::TrackHeaderHost::PluginLaneOption> options;
    collectHostedPluginLaneOptions(audioEngine.getGraph(), timelineDoc, options);
    collectChannelStripSendLaneOptions(audioEngine.getGraph(),
                                       const_cast<MainComponent*>(this)->graphEditor.getMacros(), timelineDoc, options);
    return options;
}

synth::LaneId MainComponent::addPluginAutomationLane(const synth::ui::TrackHeaderHost::PluginLaneOption& option) {
    const synth::LaneId laneId = addLaneForOption(option, std::nullopt);
    if (!laneId.isValid())
        return {};

    ensureDockOpenFor(synth::ui::BottomDockComponent::Tab::Timeline);
    detail::showLaneWhenSettled(timelineSlide_, timelinePanel, isBottomDockVisible, laneId, *this);
    return laneId;
}

// The MIDI-destinations picker's row list — every node in the live graph that actually CONSUMES
// MIDI in its processBlock (ModuleBase::acceptsMidi(), corrected per module by an audit of every
// module's processBlock — see Tests/Modules/ModuleMidiFlagsTests.cpp for the full table — so this is no
// longer a hardcoded allowlist, and no module can advertise a MIDI jack that silently did
// nothing). MIDI SOURCES are still deliberately excluded: a pure source
// (Track In / External MIDI / MIDI Keyboard) has acceptsMidi()==false by construction — see
// isMidiInstrumentType's own comment for why a source must never be offered as a destination — so
// checking acceptsMidi() alone already leaves them out without a separate "is it a source" test.
// Disambiguated exactly like getAvailableTrackInNodes(): "#id" appears only when some other
// candidate shares its plain display name.
std::vector<synth::ui::TrackHeaderHost::MidiDestinationOption>
MainComponent::getMidiDestinationOptions(synth::TrackId forTrack) {
    std::vector<synth::ui::TrackHeaderHost::MidiDestinationOption> options;
    const auto* track = timelineDoc.getTrack(forTrack);
    if (track == nullptr || track->bindingUuid.isEmpty())
        return options; // unbound/orphaned: nothing resolvable to wire FROM

    auto* trackInNode = findNodeByUuid(track->bindingUuid);
    if (trackInNode == nullptr)
        return options; // the bound node is gone — reconcile marks this orphaned elsewhere

    auto& graph = audioEngine.getGraph();
    std::vector<juce::AudioProcessorGraph::Node*> candidates;
    for (auto* node : graph.getNodes()) {
        if (node == nullptr)
            continue;
        auto* module = dynamic_cast<ModuleBase*>(node->getProcessor());
        if (module == nullptr || !module->acceptsMidi() || synth::isMacroPortNode(module))
            continue;
        candidates.push_back(node);
    }

    // "Connected" means the Track In's MIDI reaches the node, directly or through macro ports.
    std::set<juce::uint32> reachedUids;
    for (const auto& leg : synth::findMidiNodesReachedFrom(graph, trackInNode->nodeID))
        reachedUids.insert(leg.node.uid);

    std::map<juce::String, int> nameOccurrences;
    for (auto* node : candidates)
        ++nameOccurrences[describeNodeForBinding(node)];

    for (auto* node : candidates) {
        const juce::String name = describeNodeForBinding(node);
        const juce::String display =
            nameOccurrences[name] > 1 ? name + " #" + juce::String((int)node->nodeID.uid) : name;
        const bool connected = reachedUids.count(node->nodeID.uid) != 0;
        options.push_back({display, node->nodeID.uid, connected, detail::isMidiInstrumentNode(node->getProcessor())});
    }
    return options;
}

void MainComponent::setMidiDestinationConnected(synth::TrackId forTrack, juce::uint32 nodeUid, bool connect) {
    const auto* track = timelineDoc.getTrack(forTrack);
    if (track == nullptr || track->bindingUuid.isEmpty())
        return; // stale popup: the track lost its binding since the list was built — no-op, never crash

    auto* trackInNode = findNodeByUuid(track->bindingUuid);
    if (trackInNode == nullptr)
        return; // stale popup: the bound node is gone

    auto& graph = audioEngine.getGraph();
    juce::AudioProcessorGraph::Node* targetNode = nullptr;
    for (auto* node : graph.getNodes()) {
        if (node != nullptr && node->nodeID.uid == nodeUid) {
            targetNode = node;
            break;
        }
    }
    if (targetNode == nullptr)
        return; // stale popup: the target node no longer resolves

    const auto trackInId = trackInNode->nodeID;
    const auto targetId = targetNode->nodeID;
    const auto reachLegs = [&graph, trackInId, targetId] {
        std::vector<juce::AudioProcessorGraph::Connection> legs;
        for (const auto& leg : synth::findMidiNodesReachedFrom(graph, trackInId))
            if (leg.node == targetId)
                legs.push_back(leg.lastLeg);
        return legs;
    };
    if (connect == !reachLegs().empty())
        return; // already in the requested state

    // The cable enters and leaves macros through MIDI ports like a mixer send does; disconnecting removes
    // the last leg onto the target (not the Track In's first edge) so a port shared by another
    // destination in the same macro survives.
    const auto mutation = [&graph, &reachLegs, trackInId, targetId, connect] {
        if (connect)
            return graph.addConnection({{trackInId, juce::AudioProcessorGraph::midiChannelIndex},
                                        {targetId, juce::AudioProcessorGraph::midiChannelIndex}});
        bool removed = false;
        for (const auto& leg : reachLegs())
            removed = graph.removeConnection(leg) || removed;
        return removed;
    };
    undoManager.recordGraphAndMacroChange(graph, graphEditor.getMacros(), [&] {
        graphEditor.getMacroController().applyProgrammaticConnectionChange(
            graphEditor.getAutoCreateMacroPortsOnDragEnabled(), mutation);
        graphEditor.updateComponents();
    });
    reconcileTimelineAfterGraphChange();
}

std::vector<synth::ui::TrackHeaderHost::MidiDestinationOption>
MainComponent::getMidiDestinationOptionsForTest(synth::TrackId id) {
    return getMidiDestinationOptions(id);
}

void MainComponent::setMidiDestinationConnectedForTest(synth::TrackId id, juce::uint32 nodeUid, bool connect) {
    setMidiDestinationConnected(id, nodeUid, connect);
}

void MainComponent::auditionTrackNote(synth::TrackId forTrack, int pitch, int velocity, bool noteOn) {
    // The Track In node's MIDI output is where the track's destinations are wired FROM (see trackInSource).
    auto* source = trackInSource(forTrack);
    if (source == nullptr)
        return;

    // NO structural change, NO undo step and NO doc mutation: a preview is not an edit. The push is
    // wait-free and a full FIFO simply drops the event (see pushAuditionNote) — nothing here may
    // block, because this is the mouse-down that is still unwinding.
    source->pushAuditionNote(pitch, velocity, noteOn);
}

bool MainComponent::isPluginScanInProgress() const { return getPluginScanService().isScanning(); }

// A test-mode launch never scans the installed plugins (Main.cpp skips the startup scan the same way), so a
// track header's instrument list does not start one either.
void MainComponent::ensureInstrumentPluginsScanned() {
    if (synth::testmode::isAutomationRun())
        return;
    maybeStartEagerPluginScan();
}

// The colour picker's favourites shelf persists here: the only TrackHeaderHost override that isn't
// graph/timeline plumbing (see ColourPickerPopup.h).
juce::ApplicationProperties* MainComponent::getAppProperties() { return &appProperties; }

synth::ui::TrackChannelLinkSurface* MainComponent::getChannelLinkSurface() { return &trackChannelLink_; }

synth::ui::LfoCurveAccess* MainComponent::getLfoCurves() {
    if (lfoCurves_ == nullptr)
        lfoCurves_ = std::make_unique<synth::ui::GraphLfoCurves>(audioEngine, undoManager);
    return lfoCurves_.get();
}

std::shared_ptr<void> MainComponent::holdTrackPolyStates() {
    return std::make_shared<synth::ui::PolyChainController::StateBatch>(graphEditor.getPolyChain());
}

// The Mono/Poly switch on a track header: the voice graph that starts at the track's source node, switched by the
// same controller (question, ONE undo step, toast) a card's Poly pill uses.
synth::ui::TrackPolyState MainComponent::getTrackPolyState(synth::TrackId forTrack) {
    const auto* track = timelineDoc.getTrack(forTrack);
    if (track == nullptr || track->bindingUuid.isEmpty())
        return synth::ui::TrackPolyState::none;
    auto* source = findNodeByUuid(track->bindingUuid);
    return source != nullptr ? graphEditor.getPolyChain().trackPolyState(source->nodeID)
                             : synth::ui::TrackPolyState::none;
}

void MainComponent::setTrackPoly(synth::TrackId forTrack, bool poly) {
    const auto* track = timelineDoc.getTrack(forTrack);
    if (track == nullptr || track->bindingUuid.isEmpty())
        return;
    if (auto* source = findNodeByUuid(track->bindingUuid))
        graphEditor.getPolyChain().trackPolyClicked(source->nodeID, poly);
}

namespace {

// Signal blocks on the device inputs an audio track records from. Cheap on purpose: the panel asks at its meter rate,
// so it never probes a closed driver as AudioEngine::getAudioInputInfo can.
synth::ui::TrackInputActivity audioInputActivity(AudioEngine& engine, const synth::AudioInputChoice& input) {
    synth::ui::TrackInputActivity activity;
    if (input.kind != synth::AudioInputChoice::Kind::Device)
        return activity; // nothing from outside to watch
    synth::AudioInputStatus status;
    status.hosted = engine.isHosted();
    for (int channel = 0; channel < 32; ++channel)
        if (engine.isInputChannelActive(channel))
            status.activeMask |= std::uint32_t{1} << channel;
    if (!status.hosted) {
        auto& manager = engine.getDeviceManager();
        status.deviceName = manager.getAudioDeviceSetup().inputDeviceName;
        if (auto* device = manager.getCurrentAudioDevice(); device != nullptr && input.inputName.isNotEmpty())
            status.layout = engine.getInputLayoutStore().slotsFor(
                manager.getCurrentAudioDeviceType(), status.deviceName, device->getInputChannelNames().size());
    }
    const auto resolved = synth::resolveAudioInput(input, status);
    if (!resolved.connected)
        return activity;
    for (int c = resolved.firstChannel; c < resolved.firstChannel + resolved.numChannels; ++c)
        activity.passed += engine.getInputSignalCount(c);
    activity.inputKey = "audio " + juce::String(resolved.firstChannel) + " " + juce::String(resolved.numChannels);
    return activity;
}

// The notes from a MIDI track's input, split into those on its channel and those on another.
synth::ui::TrackInputActivity midiInputActivity(AudioEngine& engine, const synth::Track& track) {
    synth::ui::TrackInputActivity activity;
    auto& sources = engine.getMidiInputSources();
    const auto id = synth::resolveMidiInputId(track.midiInputId, track.midiInputName, engine.getAvailableMidiInputs());
    const int source = id.isEmpty() ? synth::MidiInputSources::kNoSource : sources.sourceFor(id);
    if (id.isNotEmpty() && source == synth::MidiInputSources::kNoSource)
        return activity; // every lane is taken: kNoSource would read every device
    std::uint32_t newestFiltered = 0;
    for (int channel = 1; channel <= synth::MidiInputSources::kNumChannels; ++channel) {
        const auto count = sources.getNoteCount(source, channel);
        if (track.midiInputChannel == 0 || track.midiInputChannel == channel) {
            activity.passed += count;
            continue;
        }
        activity.filtered += count;
        if (const auto stamp = sources.getNoteStamp(source, channel); stamp > newestFiltered) {
            newestFiltered = stamp;
            activity.filteredChannel = channel;
        }
    }
    activity.inputKey = "midi " + id + " " + juce::String(track.midiInputChannel);
    return activity;
}

} // namespace

void MainComponent::readTrackInputActivity(synth::TrackId trackId, synth::ui::TrackInputActivity& activity) {
    const auto* track = timelineDoc.getTrack(trackId);
    if (track == nullptr)
        return;
    if (track->kind == synth::TrackKind::Midi)
        activity = midiInputActivity(audioEngine, *track);
    if (const auto uuid = synth::canvasMidiSourceUuid(track->midiInputId);
        track->kind == synth::TrackKind::Midi && uuid.isNotEmpty() && findNodeByUuid(uuid) == nullptr)
        activity = {0, 0, 0, "deleted " + uuid, synth::ui::midiInputState(*track, {}).note};
    if (track->kind == synth::TrackKind::Audio)
        activity = audioInputActivity(audioEngine, track->audioInput);
}

std::vector<synth::ui::TrackHeaderHost::MidiInputDevice> MainComponent::getMidiInputDevices() {
    std::vector<synth::ui::TrackHeaderHost::MidiInputDevice> devices;
    for (const auto& info : audioEngine.getAvailableMidiInputs())
        devices.push_back({info.identifier, info.name});
    for (auto* node : audioEngine.getGraph().getNodes()) {
        if (!synth::CanvasMidiSources::canRecordFrom(node->getProcessor()))
            continue;
        const auto uuid = synth::AIStateMapper::ensureNodeUuid(node);
        const auto* macro = graphEditor.getMacros().findByMember(uuid);
        devices.push_back({synth::canvasMidiInputId(uuid), synth::moduleTitle(*node), true,
                           macro != nullptr ? macro->name : juce::String()});
    }
    return devices;
}
