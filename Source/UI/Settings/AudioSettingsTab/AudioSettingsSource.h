#pragma once

#include "AudioEngine/AudioInputLayoutStore.h"
#include <cstdint>
#include <juce_audio_devices/juce_audio_devices.h>
#include <vector>

namespace synth::audio {
struct Transports; // AudioEngine/AudioBluetooth.h
} // namespace synth::audio

// What the Settings Audio tab asks of the machine and the app, behind one seam so a test feeds it a fake interface
// and never depends on the audio hardware it runs on. MainComponent answers it from its AudioEngine
// (MainComponentAudioSettingsSource.h); the tab falls back to DeviceManagerSettingsSource when it is given none.
// Message thread only.
struct AudioInterfaceInfo {
    juce::String deviceType;         // "CoreAudio"
    juce::String deviceName;         // the interface the inputs belong to; empty when none is open
    int numInputs = 0;               // jacks the interface has (at most synth::AudioInputLayoutStore::kMaxJacks shown)
    std::uint32_t usedMask = 0;      // bit c set = jack c is turned on
    double sampleRate = 0.0;         // Hz, 0 when nothing is open
    int bufferSamples = 0;           // 0 when nothing is open
    int recordingLatencySamples = 0; // input + graph + output, as a take is shifted by it
};

struct AudioMidiDevice {
    juce::String identifier;
    juce::String name;
    bool enabled = false;  // inputs: ticked (feeds the patch); outputs: the chosen one
    int clockOffsetMs = 0; // clock outputs only
    juce::String blocked;  // why this port cannot be used; empty when it can
};

class AudioSettingsSource {
public:
    /** The furthest a port's clock can be moved, earlier or later. */
    static constexpr int kMaxClockOffsetMs = 100;

    virtual ~AudioSettingsSource() = default;

    virtual AudioInterfaceInfo currentInterface() = 0;
    /** Records the open interface as used (a first sighting gets an empty entry). */
    virtual void noteOpenInterface() = 0;
    virtual synth::AudioInputLayoutStore& layoutStore() = 0;
    /** Whether the machine has that interface now, in use or not. */
    virtual bool isInterfacePresent(const juce::String& /*deviceType*/, const juce::String& /*deviceName*/) {
        return false;
    }
    /** How devices are connected; CoreAudio unless the source says otherwise. */
    virtual synth::audio::Transports transports();
    /** The loudest sample on 0-based jack since the last read (reading resets it). */
    virtual float readInputPeak(int jack) = 0;
    /** The "Use" tick: turns `numJacks` jacks from `firstJack` on or off on the device, leaving the rest as they are.
     */
    virtual void setInputsUsed(int firstJack, int numJacks, bool used) = 0;

    virtual std::vector<AudioMidiDevice> midiInputs() = 0;
    virtual void setMidiInputEnabled(const juce::String& identifier, bool enabled) = 0;
    /** The outputs on offer; the one `enabled` is the chosen one (none = no MIDI output). */
    virtual std::vector<AudioMidiDevice> midiOutputs() = 0;
    virtual void setMidiOutput(const juce::String& identifier) = 0;
    /** Every MIDI output with its "Send clock" switch (`enabled`); empty when this source sends no clock (a hosted
     * plugin or a source without an engine). */
    virtual std::vector<AudioMidiDevice> midiClockOutputs() { return {}; }
    /** Sends the project's MIDI clock, Start and Stop to this output, or stops doing so. */
    virtual void setMidiClockOutput(const juce::String& /*identifier*/, bool /*enabled*/) {}
    /** Sends this output's clock `ms` later (negative: earlier), saved even while its clock is off. */
    virtual void setMidiClockOffset(const juce::String& /*identifier*/, int /*ms*/) {}

    /** The Render cores setting (0 Auto, n cores); -1 when this source cannot render on several cores. */
    virtual int renderCores() { return -1; }
    /** Saves the setting and applies it at once (the workers swap in while the device plays). */
    virtual void setRenderCores(int) {}
    virtual int machineCores() { return juce::SystemStats::getNumPhysicalCpus(); }
};

// The source for a tab given none: reads the juce::AudioDeviceManager directly, keeps its own layout store, has no
// engine to read levels or latency from.
class DeviceManagerSettingsSource : public AudioSettingsSource {
public:
    explicit DeviceManagerSettingsSource(juce::AudioDeviceManager& deviceManager)
        : deviceManager_(deviceManager) {}

    AudioInterfaceInfo currentInterface() override;
    void noteOpenInterface() override;
    synth::AudioInputLayoutStore& layoutStore() override { return store_; }
    bool isInterfacePresent(const juce::String& deviceType, const juce::String& deviceName) override;
    float readInputPeak(int) override { return 0.0f; }
    void setInputsUsed(int firstJack, int numJacks, bool used) override;
    std::vector<AudioMidiDevice> midiInputs() override;
    void setMidiInputEnabled(const juce::String& identifier, bool enabled) override;
    std::vector<AudioMidiDevice> midiOutputs() override;
    void setMidiOutput(const juce::String& identifier) override;

private:
    juce::AudioDeviceManager& deviceManager_;
    synth::AudioInputLayoutStore store_;
};
