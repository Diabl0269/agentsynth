// Concern: the engine-backed source of the Settings Audio tab.
#include "MainComponent/MainComponentAudioSettingsSource.h"

#include "AudioEngine/AudioBluetooth.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/HardwareMidiOut.h"
#include "AudioEngine/MidiClockPorts.h"
#include "AudioEngine/MidiInputChoices.h"
#include "AudioEngine/MidiPortNames.h"
#include "AudioEngine/RenderCores.h"
#include "TestMode/AutomationHiding.h"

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

// A plugin opens no hardware MIDI, so it keeps the device manager's own list.
std::vector<AudioMidiDevice> EngineSettingsSource::midiInputs() {
    if (engine_.isHosted())
        return ::DeviceManagerSettingsSource::midiInputs();
    std::vector<AudioMidiDevice> devices;
    for (const auto& info : engine_.getAvailableMidiInputs())
        devices.push_back(
            {info.identifier, info.name, engine_.isMidiInputOn(info), 0, synth::whyMidiPortIsBlocked(info.name)});
    return devices;
}

void EngineSettingsSource::setMidiInputEnabled(const juce::String& identifier, bool enabled) {
    if (engine_.isHosted())
        return ::DeviceManagerSettingsSource::setMidiInputEnabled(identifier, enabled);
    for (const auto& info : engine_.getAvailableMidiInputs())
        if (info.identifier == identifier)
            engine_.setMidiInputOn(info, enabled);
    if (auto* settings = props_.getUserSettings())
        settings->setValue(kMidiInputsOffKey, engine_.getMidiInputChoices().toJson());
}

void EngineSettingsSource::applySavedMidiInputs() {
    if (auto* settings = props_.getUserSettings())
        engine_.getMidiInputChoices().loadJson(settings->getValue(kMidiInputsOffKey));
}

void EngineSettingsSource::applySavedRenderCores() {
    if (const int saved = renderCores(); saved >= 0)
        engine_.setTrackWorkerCount(synth::trackWorkersFor(saved, machineCores()));
}

std::vector<synth::MidiClockPort> EngineSettingsSource::savedPortList(const char* key) const {
    auto* settings = props_.getUserSettings();
    return settings != nullptr ? synth::parseMidiClockPorts(settings->getValue(key))
                               : std::vector<synth::MidiClockPort>{};
}

std::vector<synth::MidiClockPort> EngineSettingsSource::savedClockPorts() const {
    auto ports = savedPortList(synth::kMidiClockPortsKey);
    const auto offsets = savedPortList(synth::kMidiClockOffsetsKey);
    for (auto& port : ports)
        port.offsetMs = synth::midiClockPortOffset(offsets, port.identifier, port.name);
    return ports;
}

// A test-mode launch opens no MIDI device, so it offers a made-up synth for the rows to show, editor port and all.
std::vector<AudioMidiDevice> EngineSettingsSource::clockDevices() const {
    if (synth::testmode::isAutomationRun())
        return {{"test-synth", "Test synth"},
                {"test-synth-editor", "Test synth VST", false, 0, synth::kEditorOnlyMidiPortReason}};
    std::vector<AudioMidiDevice> devices;
    for (const auto& device : juce::MidiOutput::getAvailableDevices())
        devices.push_back({device.identifier, device.name, false, 0, synth::whyMidiPortIsBlocked(device.name)});
    return devices;
}

// A plugin's host owns the clock, so a hosted engine lists no outputs and the tab shows no switches.
std::vector<AudioMidiDevice> EngineSettingsSource::midiClockOutputs() {
    if (engine_.isHosted())
        return {};
    auto devices = clockDevices();
    const auto saved = savedPortList(synth::kMidiClockPortsKey);
    const auto offsets = savedPortList(synth::kMidiClockOffsetsKey);
    for (auto& device : devices) {
        device.enabled = device.blocked.isEmpty() && synth::midiClockPortOn(saved, device.identifier, device.name);
        device.clockOffsetMs = synth::midiClockPortOffset(offsets, device.identifier, device.name);
    }
    return devices;
}

void EngineSettingsSource::setMidiClockOutput(const juce::String& identifier, bool enabled) {
    if (engine_.isHosted())
        return;
    juce::String name;
    for (const auto& device : clockDevices())
        if (device.identifier == identifier)
            name = device.name;
    const auto saved = synth::withMidiClockPort(savedPortList(synth::kMidiClockPortsKey), identifier, name, enabled);
    if (auto* settings = props_.getUserSettings())
        settings->setValue(synth::kMidiClockPortsKey, synth::formatMidiClockPorts(saved));
    engine_.getMidiClock().setPorts(savedClockPorts());
}

void EngineSettingsSource::setMidiClockOffset(const juce::String& identifier, int ms) {
    if (engine_.isHosted())
        return;
    juce::String name;
    for (const auto& device : clockDevices())
        if (device.identifier == identifier)
            name = device.name;
    const auto offsets = synth::withMidiClockOffset(savedPortList(synth::kMidiClockOffsetsKey), identifier, name, ms);
    if (auto* settings = props_.getUserSettings())
        settings->setValue(synth::kMidiClockOffsetsKey, synth::formatMidiClockPorts(offsets));
    engine_.getMidiClock().setPorts(savedClockPorts());
}

void EngineSettingsSource::applySavedMidiClock(bool devicesChanged) {
    if (engine_.isHosted())
        return;
    if (synth::testmode::isAutomationRun()) {
        std::vector<synth::MidiPortRef> ports;
        for (const auto& device : clockDevices())
            ports.push_back({device.identifier, device.name});
        engine_.getHardwareMidi().setStandInPorts(std::move(ports));
    }
    const auto saved = savedClockPorts();
    engine_.getMidiClock().setPorts(saved);
    if (devicesChanged)
        engine_.getHardwareMidi().devicesChanged(); // an output may have come back, or gone
}

} // namespace synth::maincomponent
