// Concern: the rows of the picker that changes a MIDI track's Input.
#include "UI/Timeline/TimelineRoutingPane/MidiInputPicker.h"

#include "UI/Graph/CableColour.h"
#include "UI/Timeline/TimelineRoutingPane/MidiInputState.h"
#include <algorithm>

namespace synth::ui {

namespace {
constexpr const char* kDevices = "MIDI devices";
constexpr const char* kCanvas = "On the canvas";

using Input = TrackHeaderHost::MidiInputDevice;

ModMatrixPicker::Item emptyRow(const juce::String& category, const juce::String& text) {
    ModMatrixPicker::Item row;
    row.id = -1;
    row.category = category;
    row.text = text;
    row.enabled = false;
    return row;
}
} // namespace

MidiInputChoices collectMidiInputChoices(const synth::Track& track, const std::vector<Input>& inputs) {
    MidiInputChoices choices;
    const auto state = midiInputState(track, inputs);
    const auto missingRow = [&](const char* category) {
        ModMatrixPicker::Item row;
        row.id = (int)inputs.size() + 2; // past every pick
        row.category = category;
        row.text = state.text;
        row.ticked = row.warning = true;
        if (state.onCanvas)
            row.familyIcon = ModuleCategory::Sequencing;
        return row;
    };
    const auto addSection = [&](const char* category, bool onCanvas, const char* whenEmpty) {
        const auto before = choices.items.size();
        for (const auto& input : inputs) {
            if (input.onCanvas != onCanvas)
                continue;
            choices.picks.push_back(input);
            ModMatrixPicker::Item row;
            row.id = (int)choices.picks.size();
            row.category = category;
            row.text = input.name;
            row.ticked = !state.everyInput && input.identifier == state.identifier;
            if (onCanvas) {
                row.familyIcon = ModuleCategory::Sequencing;
                const auto sameName = std::count_if(inputs.begin(), inputs.end(), [&](const Input& other) {
                    return other.onCanvas && other.name == input.name;
                });
                if (sameName > 1)
                    row.hint = input.macroName;
                row.searchText = input.macroName;
                if (row.hint.isNotEmpty())
                    row.accessibleName = input.name + ", in " + input.macroName;
            }
            choices.items.push_back(std::move(row));
        }
        if (state.missing && state.onCanvas == onCanvas)
            choices.items.push_back(missingRow(category));
        if (choices.items.size() == before)
            choices.items.push_back(emptyRow(category, whenEmpty));
    };

    choices.picks.push_back({});
    ModMatrixPicker::Item every;
    every.id = 1;
    every.text = kEveryMidiInput;
    every.ticked = state.everyInput;
    choices.items.push_back(every);
    addSection(kDevices, false, "No MIDI inputs connected");
    addSection(kCanvas, true, "Nothing on the canvas plays notes");
    return choices;
}

std::unique_ptr<ModMatrixPicker> buildMidiInputPicker(MidiInputChoices choices,
                                                      std::function<void(const Input&)> onPick) {
    auto picker = std::make_unique<ModMatrixPicker>(
        "input", std::move(choices.items), 0, [picks = std::move(choices.picks), onPick = std::move(onPick)](int id) {
            if (id >= 1 && id <= (int)picks.size() && onPick)
                onPick(picks[(size_t)id - 1]);
        });
    picker->setAccessibleNames("MIDI input", "Search MIDI devices, sequencers and keyboards");
    return picker;
}

} // namespace synth::ui
