#pragma once

#include "UI/Settings/AudioSettingsTab/AudioSettingsSource.h"
#include <juce_data_structures/juce_data_structures.h>

class AudioEngine;

namespace synth {
struct MidiClockPort; // AudioEngine/MidiClockOut.h, included by the .cpp only
}

namespace synth::maincomponent {

/** The user setting that holds Settings > Audio's Render cores (0 Auto, n cores). */
inline constexpr const char* kRenderCoresKey = "renderCores";
/** The user setting that lists the MIDI inputs switched off in Settings > Audio (synth::MidiInputChoices JSON). */
inline constexpr const char* kMidiInputsOffKey = "midiInputsOff";

// MainComponent's answer to the Settings Audio tab (AudioSettingsSource): the open interface as the engine sees it,
// the engine's input layout store and input levels, the Use tick through the engine's input switch-on, and the
// recording latency a take is shifted by. MIDI input switches are the engine's (every input is on until
// switched off, saved here); the rest comes from the device manager.
class EngineSettingsSource : public ::DeviceManagerSettingsSource {
public:
    EngineSettingsSource(AudioEngine& engine, juce::ApplicationProperties& props);

    AudioInterfaceInfo currentInterface() override;
    void noteOpenInterface() override;
    synth::AudioInputLayoutStore& layoutStore() override;
    synth::audio::Transports transports() override;
    float readInputPeak(int jack) override;
    void setInputsUsed(int firstJack, int numJacks, bool used) override;
    std::vector<AudioMidiDevice> midiClockOutputs() override;
    void setMidiClockOutput(const juce::String& identifier, bool enabled) override;
    void setMidiClockOffset(const juce::String& identifier, int ms) override;
    /** Message thread: sends clock to the saved outputs, and opens again any that could not be (a device came back). */
    void applySavedMidiClock(bool devicesChanged = false);
    int renderCores() override;
    void setRenderCores(int renderCores) override;
    std::vector<AudioMidiDevice> midiInputs() override;
    void setMidiInputEnabled(const juce::String& identifier, bool enabled) override;
    /** Message thread, before the engine opens its inputs: loads the switched-off list from the saved setting. */
    void applySavedMidiInputs();
    /** Message thread, before the device first starts: sets the engine's worker count from the saved setting. */
    void applySavedRenderCores();
    /** Message thread, at start-up: the saved Render cores and MIDI clock outputs. */
    void applySavedAudioSettings() {
        applySavedRenderCores();
        applySavedMidiClock();
    }

private:
    std::vector<synth::MidiClockPort> savedClockPorts() const; // each with its saved offset
    std::vector<synth::MidiClockPort> savedPortList(const char* key) const;
    /** The outputs the clock rows are built from. */
    std::vector<AudioMidiDevice> clockDevices() const;

    AudioEngine& engine_;
    juce::ApplicationProperties& props_;
};

} // namespace synth::maincomponent
