// Concern: what a MIDI track's saved input is now, in words.
#include "UI/Timeline/TimelineRoutingPane/MidiInputState.h"

#include "AudioEngine/CanvasMidiSources.h"
#include "AudioEngine/MidiInputChoices.h"
#include <algorithm>

namespace synth::ui {

namespace {
using Input = TrackHeaderHost::MidiInputDevice;

const Input* find(const std::vector<Input>& inputs, const juce::String& identifier) {
    const auto it =
        std::find_if(inputs.begin(), inputs.end(), [&](const Input& i) { return i.identifier == identifier; });
    return it != inputs.end() ? &*it : nullptr;
}
} // namespace

juce::String deletedCanvasInputNote(const juce::String& name) {
    return name + " is no longer on the canvas, so this track records nothing.";
}

MidiInputState midiInputState(const synth::Track& track, const std::vector<Input>& inputs) {
    MidiInputState state;
    if (track.midiInputId.isEmpty()) {
        state.text = kEveryMidiInput;
        return state;
    }
    state.everyInput = false;
    state.onCanvas = synth::canvasMidiSourceUuid(track.midiInputId).isNotEmpty();
    // A replug can change a device's identifier, so the saved one is matched against what is connected now.
    juce::Array<juce::MidiDeviceInfo> devices;
    for (const auto& input : inputs)
        if (!input.onCanvas)
            devices.add({input.name, input.identifier});
    state.identifier = synth::resolveMidiInputId(track.midiInputId, track.midiInputName, devices);
    const auto* live = find(inputs, state.identifier);
    state.missing = live == nullptr;
    state.name = track.midiInputName.isNotEmpty() ? track.midiInputName : track.midiInputId;
    if (state.onCanvas && live != nullptr)
        state.name = live->name;
    else if (state.onCanvas && track.midiInputName.isEmpty())
        state.name = "The module"; // a saved uuid is no name
    state.text = state.name;
    if (state.missing) {
        state.text += state.onCanvas ? " (deleted)" : " (not connected)";
        state.note = state.onCanvas ? deletedCanvasInputNote(state.name)
                                    : state.name + " is not connected, so this track records nothing.";
    }
    return state;
}

} // namespace synth::ui
