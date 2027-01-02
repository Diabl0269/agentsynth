#pragma once

#include <functional>
#include <juce_audio_devices/juce_audio_devices.h>

namespace synth {

/**
 * @brief The MIDI inputs the user switched off in Settings > Audio. docs/architecture/audio-engine.md#midi-inputs.
 *
 * Every input is used unless it is listed here: the device manager only remembers the inputs that are on, so it
 * cannot tell "never touched" from "switched off". A device is matched by identifier; an entry whose identifier is
 * not connected also matches by name, so a replug under a new identifier stays off. Message thread.
 */
class MidiInputChoices {
public:
    bool isOff(const juce::MidiDeviceInfo& device, const juce::Array<juce::MidiDeviceInfo>& available) const;
    /** Lists or unlists `device`; true when the list changed. */
    bool setOff(const juce::MidiDeviceInfo& device, bool off, const juce::Array<juce::MidiDeviceInfo>& available);

    juce::String toJson() const;
    /** Replaces the list; anything unreadable empties it. */
    void loadJson(const juce::String& json);

private:
    static bool matches(const juce::MidiDeviceInfo& entry, const juce::MidiDeviceInfo& device,
                        const juce::Array<juce::MidiDeviceInfo>& available);

    juce::Array<juce::MidiDeviceInfo> off_;
};

/** What the engine has to open and close so its MIDI inputs match what is connected. */
struct MidiInputPlan {
    juce::Array<juce::MidiDeviceInfo> open; // connected, wanted, not open yet
    juce::StringArray close;                // identifiers that are open but unplugged or switched off
};

/** `wanted` says whether a connected input should be in use (before the user's switches); `closeUnplugged` is false
 *  where stopping a device that has gone is unsafe. */
MidiInputPlan planMidiInputs(const juce::Array<juce::MidiDeviceInfo>& available,
                             const juce::Array<juce::MidiDeviceInfo>& open, const MidiInputChoices& choices,
                             const std::function<bool(const juce::String&)>& wanted, bool closeUnplugged);

/** The device a track's saved MIDI input means now: `storedId` when that is connected, else the one connected device
 *  with its saved name (a replug can change the identifier), else `storedId` unchanged. A canvas module's id
 *  always comes back unchanged: a device that happens to share its name is never it. */
juce::String resolveMidiInputId(const juce::String& storedId, const juce::String& storedName,
                                const juce::Array<juce::MidiDeviceInfo>& available);

} // namespace synth
