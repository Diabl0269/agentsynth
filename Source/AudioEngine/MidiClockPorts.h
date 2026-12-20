#pragma once

// The saved set of MIDI outputs that get the clock: the user setting's text form, and the on/off lookups the Settings
// Audio tab needs. A port is remembered by identifier with its name beside it, so a device that comes back under a new
// identifier is still the same one (docs/control/midi-clock.md#which-outputs).

#include "AudioEngine/MidiClockOut.h"
#include <vector>

namespace synth {

/** The user setting that holds the ports the clock is sent to. */
inline constexpr const char* kMidiClockPortsKey = "midiClockOutputs";

std::vector<MidiClockPort> parseMidiClockPorts(const juce::String& text);
juce::String formatMidiClockPorts(const std::vector<MidiClockPort>& ports);
/** True when `saved` holds this device: the same identifier, or the same name when the identifier differs. */
bool midiClockPortOn(const std::vector<MidiClockPort>& saved, const juce::String& identifier, const juce::String& name);
/** `saved` with this device switched on (kept once, under its current identifier) or off. */
std::vector<MidiClockPort> withMidiClockPort(std::vector<MidiClockPort> saved, const juce::String& identifier,
                                             const juce::String& name, bool on);

} // namespace synth
