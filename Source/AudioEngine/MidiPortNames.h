#pragma once

// What a MIDI port's name says: which saved choice it answers to, whether it belongs to the synth's own editor
// plugin, and which input is the other half of an output (docs/control/hardware-midi-out.md). Pure functions.

#include <juce_core/juce_core.h>
#include <optional>
#include <vector>

namespace synth {

/** A MIDI port as the system names it, or as a project or setting remembers it. */
struct MidiPortRef {
    juce::String identifier;
    juce::String name;
    bool isEmpty() const { return identifier.isEmpty() && name.isEmpty(); }
    bool operator==(const MidiPortRef& other) const { return identifier == other.identifier && name == other.name; }
    bool operator!=(const MidiPortRef& other) const { return !(*this == other); }
};

/** True for a port a synth keeps for its own editor plugin: its name's last word is "VST". The app never opens one. */
bool isEditorOnlyMidiPort(const juce::String& name);
/** Why such a port is switched off, for its row in Settings. */
inline constexpr const char* kEditorOnlyMidiPortReason = "Kept free for the synth's editor plugin";

/** That reason for an editor-only port, or nothing. */
inline juce::String whyMidiPortIsBlocked(const juce::String& name) {
    return isEditorOnlyMidiPort(name) ? juce::String(kEditorOnlyMidiPortReason) : juce::String();
}
/** Takes the editor-only ports out of a juce::AudioDeviceManager state, which would open them. */
void stripEditorOnlyMidiPorts(juce::XmlElement& deviceSetup);

/** The port in `available` a remembered one means: the same identifier, else the same name (an identifier can change
    when the device is plugged in again). */
std::optional<MidiPortRef> resolveMidiPort(const std::vector<MidiPortRef>& available, const MidiPortRef& wanted);

/** Indices in `inputs` of the input(s) on the same device as `output`, matched by name. Two devices of the same name
    pair up by order when there are as many inputs as outputs of that name; otherwise every one of them counts. */
std::vector<int> inputsPairedWithOutput(const MidiPortRef& output, const std::vector<MidiPortRef>& outputs,
                                        const std::vector<MidiPortRef>& inputs);

} // namespace synth
