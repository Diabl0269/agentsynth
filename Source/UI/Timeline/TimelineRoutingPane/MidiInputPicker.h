#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Timeline/TimelineTrackHeaderComponent/TimelineTrackHeaderComponent.h"
#include <functional>
#include <memory>
#include <vector>

// MidiInputPicker.h (docs/timeline/tracks.md#the-input-row): the searchable list the routing pane's MIDI Input button
// opens: "All MIDI inputs", the connected devices, then the canvas modules that play notes.
namespace synth::ui {

struct MidiInputChoices {
    std::vector<ModMatrixPicker::Item> items;
    std::vector<TrackHeaderHost::MidiInputDevice> picks; // item id N picks picks[N - 1]; an empty one is every input
};
/** The rows for `track`. The ticked row of a missing input has an id past the end of `picks`: picking it changes
 *  nothing. Two canvas modules of the same name show the macro each sits in. */
MidiInputChoices collectMidiInputChoices(const synth::Track& track,
                                         const std::vector<TrackHeaderHost::MidiInputDevice>& inputs);

/** `onPick` gets the chosen input; the caller launches the picker. */
std::unique_ptr<ModMatrixPicker>
buildMidiInputPicker(MidiInputChoices choices, std::function<void(const TrackHeaderHost::MidiInputDevice&)> onPick);

} // namespace synth::ui
