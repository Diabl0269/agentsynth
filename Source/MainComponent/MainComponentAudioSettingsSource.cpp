// Concern: the engine-backed source of the Settings Audio tab.
#include "MainComponent/MainComponentAudioSettingsSource.h"

#include "AudioEngine/AudioBluetooth.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/MidiClockPorts.h"
#include "AudioEngine/RenderCores.h"

namespace synth::maincomponent {

EngineSettingsSource::EngineSettingsSource(AudioEngine& engine, juce::ApplicationProperties& props)
    : ::DeviceManagerSettingsSource(engine.getDeviceManager())
    , engine_(engine)
    , props_(props) {}

AudioInterfaceInfo EngineSettingsSource::currentInterface() {
    const auto input = engine_.getAudioInputInfo();
    AudioInterfaceInfo info;
    info.deviceType = engine_.getDeviceManager().getCurrentAudioDeviceType();
    info.deviceName = input.deviceName;
    info.numInputs = input.deviceInputs;
    info.usedMask = input.activeMask;
    if (auto* device = engine_.getDeviceManager().getCurrentAudioDevice()) {
        info.sampleRate = device->getCurrentSampleRate();
        info.bufferSamples = device->getCurrentBufferSizeSamples();
    }
    info.recordingLatencySamples = engine_.getRecordingLatencySamples();
    return info;
}

// Only a first sighting is recorded here: the engine stamps the interface as used on every device change, and a
// refresh of the tab must not re-save the layout.
void EngineSettingsSource::noteOpenInterface() {
    const auto info = currentInterface();
    if (info.deviceName.isNotEmpty() && !engine_.getInputLayoutStore().has(info.deviceType, info.deviceName))
        engine_.noteOpenInterface();
}

synth::AudioInputLayoutStore& EngineSettingsSource::layoutStore() { return engine_.getInputLayoutStore(); }

synth::audio::Transports EngineSettingsSource::transports() { return engine_.getDeviceTransports(); }

float EngineSettingsSource::readInputPeak(int jack) { return engine_.readInputPeak(jack); }

void EngineSettingsSource::setInputsUsed(int firstJack, int numJacks, bool used) {
    engine_.setDeviceInputsUsed(firstJack, numJacks, used);
}

// Only a live device block ever renders on the workers, so a hosted engine (the plugin) has nothing to offer here.
int EngineSettingsSource::renderCores() {
    if (engine_.isHosted())
        return -1;
    auto* settings = props_.getUserSettings();
    return settings != nullptr ? settings->getIntValue(kRenderCoresKey, synth::kDefaultRenderCores)
                               : synth::kDefaultRenderCores;
}

// setTrackWorkerCount swaps the new pool and plan in under the running device, so the change needs no restart.
void EngineSettingsSource::setRenderCores(int renderCores) {
    if (engine_.isHosted())
        return;
    if (auto* settings = props_.getUserSettings())
        settings->setValue(kRenderCoresKey, std::max(0, renderCores));
    engine_.setTrackWorkerCount(synth::trackWorkersFor(renderCores, machineCores()));
}

void EngineSettingsSource::applySavedRenderCores() {
    if (const int saved = renderCores(); saved >= 0)
        engine_.setTrackWorkerCount(synth::trackWorkersFor(saved, machineCores()));
}

std::vector<synth::MidiClockPort> EngineSettingsSource::savedClockPorts() const {
    auto* settings = props_.getUserSettings();
    return settings != nullptr ? synth::parseMidiClockPorts(settings->getValue(synth::kMidiClockPortsKey))
                               : std::vector<synth::MidiClockPort>{};
}

// A plugin's host owns the clock, so a hosted engine lists no outputs and the tab shows no switches.
std::vector<AudioMidiDevice> EngineSettingsSource::midiClockOutputs() {
    std::vector<AudioMidiDevice> devices;
    if (engine_.isHosted())
        return devices;
    const auto saved = savedClockPorts();
    for (const auto& device : juce::MidiOutput::getAvailableDevices())
        devices.push_back(
            {device.identifier, device.name, synth::midiClockPortOn(saved, device.identifier, device.name)});
    return devices;
}

void EngineSettingsSource::setMidiClockOutput(const juce::String& identifier, bool enabled) {
    if (engine_.isHosted())
        return;
    juce::String name;
    for (const auto& device : juce::MidiOutput::getAvailableDevices())
        if (device.identifier == identifier)
            name = device.name;
    const auto saved = synth::withMidiClockPort(savedClockPorts(), identifier, name, enabled);
    if (auto* settings = props_.getUserSettings())
        settings->setValue(synth::kMidiClockPortsKey, synth::formatMidiClockPorts(saved));
    engine_.getMidiClock().setPorts(saved);
}

void EngineSettingsSource::applySavedMidiClock(bool devicesChanged) {
    if (engine_.isHosted())
        return;
    const auto saved = savedClockPorts();
    engine_.getMidiClock().setPorts(saved);
    if (devicesChanged)
        engine_.getMidiClock().reopen(); // an output may have come back, or sit on a device that went
}

} // namespace synth::maincomponent
