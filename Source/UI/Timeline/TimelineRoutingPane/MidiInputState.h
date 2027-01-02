#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <vector>

namespace synth::ui {

inline constexpr const char* kEveryMidiInput = "All MIDI inputs";

/** What a MIDI track's saved input is right now. */
struct MidiInputState {
    bool everyInput = true;
    bool onCanvas = false;
    bool missing = false;    // the device is not connected, or the module is no longer on the canvas
    juce::String name;       // empty for "All MIDI inputs"; a canvas module's live name while it is there
    juce::String text;       // the button's: the name, with "(not connected)" or "(deleted)" when missing
    juce::String note;       // why the track records nothing; empty unless missing
    juce::String identifier; // the input it resolves to now
};
MidiInputState midiInputState(const synth::Track& track, const std::vector<TrackHeaderHost::MidiInputDevice>& inputs);

/** The line that says a track's canvas input is gone: under the Input button and on the header's dot. */
juce::String deletedCanvasInputNote(const juce::String& name);

} // namespace synth::ui
