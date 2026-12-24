// Concern: the toolbar's port-hint warning row for whichever controller is currently selected,
// mirroring MidiRemotePanelUndo.cpp's own "re-derive a toolbar hint after every change" shape (see
// docs/control/midi-remote-device-handshake.md#device-handshake).
#include "MidiRemotePanelComponent.h"

#include "AudioEngine/AudioEngine.h"
#include "MidiRemote/ControllerHandshake.h"
#include "MidiRemote/MidiLearnController.h"

#include <juce_audio_devices/juce_audio_devices.h>

namespace synth::ui {

void MidiRemotePanelComponent::refreshPortHint() {
    juce::String text;
    if (learnController_ != nullptr && !selectedProfileId_.isEmpty())
        text = learnController_->getHandshakeIssueForProfile(selectedProfileId_);
    // Listing MIDI inputs on every live refresh is not free: only a profile off its handshake's port asks.
    bool fixOffered = false;
    if (const auto* profile = findSelectedProfile())
        if (profile->handshake.port.isNotEmpty() && !profile->input.name.contains(profile->handshake.port))
            fixOffered = synth::midi::findHandshakePortInput(*profile, getAvailableInputs()).has_value();
    toolbar_.setPortFixAvailable(fixOffered);
    if (text == toolbar_.getPortHint())
        return;
    toolbar_.setPortHint(text);
    resized(); // the hint row changes the toolbar's height -- same as setDetectActive()'s own comment
}

std::vector<synth::ControllerProfile::Input> MidiRemotePanelComponent::getAvailableInputs() const {
    if (inputsProvider_)
        return inputsProvider_();
    std::vector<synth::ControllerProfile::Input> inputs;
    for (const auto& info : juce::MidiInput::getAvailableDevices())
        inputs.push_back({info.identifier, info.name});
    return inputs;
}

// For a profile saved on the wrong sibling port (the template used to leave "LCXL3 1 MIDI Out"): the same
// retarget a fresh template apply does, as one undoable edit, then open the device and republish the sources.
bool MidiRemotePanelComponent::switchSelectedProfileToHandshakePort() {
    const auto* profile = findSelectedProfile();
    if (profile == nullptr || learnController_ == nullptr)
        return false;
    auto updated = *profile;
    if (!synth::midi::retargetInputToHandshakePort(updated, getAvailableInputs()))
        return false;
    if (!learnController_->updateProfile(updated, "Switch port"))
        return false;
    if (audioEngine_ != nullptr)
        audioEngine_->ensureMidiDeviceOpen(updated.input.name);
    learnController_->refreshSources();
    refreshPortHint();
    return true;
}

} // namespace synth::ui
