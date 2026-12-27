// Concern: wiring the protocol control surfaces (Mackie Control, docs/control/midi-remote-mcu-hui.md;
// Launch Control XL 3, docs/control/midi-remote-launch-control-xl3.md) into the app:
// the router becomes AudioEngine's one MIDI Remote sink, the controller hears every profile publish,
// reads the mixer's columns and selects through the same calls a click on a column does.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MidiRemote/OnCardParameters.h"
#include "MidiRemote/Surface/SurfaceController.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Modules/ModuleBase.h"
#include "ShortcutManager/AppCommands.h"
#include "Timeline/AutomationBinding.h"
#include "Transport/TransportNudge.h"
#include "UI/Graph/CableColour.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineZoomDepth.h"

#include <algorithm>

namespace {

std::optional<synth::midi::SurfaceModule> describeCard(GraphEditor& editor, juce::AudioProcessorGraph& graph,
                                                       juce::AudioProcessorGraph::NodeID id) {
    auto* node = graph.getNodeForId(id);
    auto* processor = node != nullptr ? node->getProcessor() : nullptr;
    for (auto* card : editor.getModuleComponents()) {
        if (processor == nullptr || card == nullptr || card->getNodeId() != id)
            continue;
        const auto* module = dynamic_cast<const ModuleBase*>(processor);
        const auto family =
            module != nullptr ? synth::ui::categoryFor(module->getModuleType()) : synth::ui::ModuleCategory::Utility;
        synth::midi::SurfaceModule result{
            card->cardTitle(), synth::theme::familyHue(synth::theme::themeOf(*card).colors, (int)family), {}};
        for (const auto& candidate : synth::midi::eligibleOnCardParameters(*card))
            result.params.push_back(
                {candidate.target.paramId, synth::captureParamIndexHint(processor, candidate.target.paramId)});
        return result;
    }
    return std::nullopt;
}

// Control mode's selected module: the canvas's own selection and cards.
void wireSelectedModule(synth::midi::SurfaceHooks& hooks, GraphEditor& editor, AudioEngine& engine) {
    hooks.selectedModule = [&editor] {
        const auto selected = editor.getSelectedNodes();
        return selected.size() == 1 ? selected.front() : juce::AudioProcessorGraph::NodeID();
    };
    hooks.describeModule = [&editor, &engine](juce::AudioProcessorGraph::NodeID id) {
        return describeCard(editor, engine.getGraph(), id);
    };
    hooks.revealModule = [&editor](juce::AudioProcessorGraph::NodeID id) {
        for (auto* card : editor.getModuleComponents())
            if (card != nullptr && card->getNodeId() == id) // off screen it is not "visible"
                editor.flyViewTo(card->getBounds().toFloat().getCentre());
    };
}

// Control mode's third knob row: the timeline's own zoom, the transport's loop and the song's markers.
void wireTimelineKnobs(synth::midi::SurfaceHooks& hooks, synth::ui::TimelinePanelComponent& panel, AudioEngine& engine,
                       const synth::TimelineDoc& doc) {
    auto& transport = engine.getTransport();
    hooks.timelineZoom = [&panel, &transport] {
        const auto& view = panel.getViewState();
        synth::ConstantTempoMap tempo;
        if (const auto snap = transport.getPositionSnapshot(); snap.sampleRate > 0.0)
            tempo = {transport.getTempoMap().bpmAtBeat(view.firstVisibleBeat), snap.sampleRate};
        const double ceiling = synth::ui::timelineMaxPixelsPerBeat(tempo, view.firstVisibleBeat);
        return synth::midi::SurfaceScale{view.pixelsPerBeat, view.minPixelsPerBeat,
                                         std::max(ceiling, view.pixelsPerBeat)};
    };
    hooks.trackHeight = [&panel] {
        return synth::midi::SurfaceScale{panel.getViewState().rowHeightScale,
                                         synth::ui::TimelineViewState::kMinRowHeightScale,
                                         synth::ui::TimelineViewState::kMaxRowHeightScale};
    };
    hooks.zoomTimelineHorizontal = [&panel](double factor) { panel.zoomTimelineHorizontal(factor); };
    hooks.zoomTimelineVertical = [&panel](double factor) { panel.zoomTimelineVertical(factor); };
    hooks.arrangementLengthBeats = [&transport, &doc] {
        return synth::arrangementWindowBeats(doc.getArrangementEndBeat(),
                                             synth::beatsPerBarOf(transport.getPositionSnapshot()));
    };
    hooks.positionText = [&transport](double beat) {
        const auto& map = transport.getTempoMap();
        const auto bar = map.barAtBeat(beat);
        const int inBar = static_cast<int>(beat - map.beatOfBar(bar) + 1.0e-6);
        return juce::String(bar + 1) + "." + juce::String(inBar + 1);
    };
    hooks.markers = [&doc] {
        std::vector<synth::midi::SurfaceMarker> markers;
        for (const auto& marker : doc.getMarkers())
            markers.push_back({marker.beat, marker.text});
        std::stable_sort(markers.begin(), markers.end(), [](const auto& a, const auto& b) { return a.beat < b.beat; });
        return markers;
    };
    hooks.transportState = [&transport] { return transport.getDocumentState(); };
    hooks.setLoop = [&transport](double start, double end, bool enabled) {
        if (!transport.isDisplayHeld()) // an offline render is driving the transport
            transport.setLoop(start, end, enabled);
    };
}

} // namespace

// Called last from wireMidiRemoteEngine(): nothing may reach the sink before the engine and the
// surfaces have their profiles. The feedback sink is standalone only, like RemoteEngine's own.
void MainComponent::wireControlSurfaces() {
    controlSurfaces_ = std::make_unique<synth::midi::ControlSurfaces>(remoteEngine, audioEngine, remoteActionInvoker_);
    auto& surfaces = controlSurfaces_->controller;
    if (!audioEngine.isHosted())
        surfaces.setFeedbackSink(&remoteFeedbackOutputs_);
    surfaces.setUndoManager(&undoManager);
    surfaces.setColumnsProvider([this] {
        return synth::buildMixerSnapshot(audioEngine.getGraph(), timelineDoc, graphEditor.getMacros()).columns;
    });

    // What a surface's buttons do beyond the graph, each through the path its on-screen button takes.
    auto& hooks = surfaces.hooks;
    hooks.selectNode = [this](juce::AudioProcessorGraph::NodeID node) {
        graphEditor.selectModule(node, /*additive=*/false);
        bottomDock.getMixerPanel().revealColumn(node); // scrolls an open mixer; never opens the dock
    };
    hooks.isNodeSelected = [this](juce::AudioProcessorGraph::NodeID node) { return graphEditor.isNodeSelected(node); };
    hooks.toggleTrackArm = [this](synth::TrackId id) { toggleTrackArm(id); };
    hooks.isTrackArmed = [this](synth::TrackId id) {
        const auto* track = timelineDoc.getTrack(id);
        return track != nullptr && track->armed;
    };
    hooks.runAction = [this](const juce::String& actionId) {
        remoteActionInvoker_.invokeRemoteCommand(AppCommands::getCommandForAction(actionId));
    };
    hooks.isPlaying = [this] { return audioEngine.getTransport().getPositionSnapshot().playing; };
    hooks.isRecording = [this] { return recordPendingPlay_ || isRecordingActive(); };
    wireSelectedModule(hooks, graphEditor, audioEngine);
    wireTimelineKnobs(hooks, timelinePanel, audioEngine, timelineDoc);

    midiLearnController_.onProfilesPublished = [this](const std::vector<synth::ControllerProfile>& profiles) {
        controlSurfaces_->controller.setProfiles(profiles);
    };
    midiLearnController_.onHandshakeOutputsChanged =
        [this](const std::map<juce::String, synth::ControllerProfile::Input>& outputs) {
            controlSurfaces_->controller.setHandshakeOutputs(outputs);
        };
    surfaces.setProfiles(midiLearnController_.getProfiles());
    surfaces.refreshLayout();
    bottomDock.getMidiRemotePanel().setSurfaceController(&surfaces);
    audioEngine.setRemoteMessageSink(&controlSurfaces_->router);
}
