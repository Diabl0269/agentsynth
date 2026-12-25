// Concern: wiring the protocol control surfaces (Mackie Control, docs/control/midi-remote-mcu-hui.md;
// Launch Control XL 3, docs/control/midi-remote-launch-control-xl3.md) into the app:
// the router becomes AudioEngine's one MIDI Remote sink, the controller hears every profile publish,
// reads the mixer's columns and selects through the same calls a click on a column does.
#include "AudioEngine/AudioEngine.h"
#include "MainComponent.h"
#include "MidiRemote/Surface/SurfaceController.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "ShortcutManager/AppCommands.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"

// What a surface's buttons do beyond the graph, each through the path its on-screen button takes.
void MainComponent::wireSurfaceHooks() {
    auto& hooks = controlSurfaces_->controller.hooks;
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
}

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
    wireSurfaceHooks();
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
