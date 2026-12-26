#pragma once

// What the piano roll keeps for its Groove chip's Feel panel: the popover it opened, the dashed ghosts it draws while
// that is open, and the source and amount last used (offered again next time). Kept out of PianoRollComponent.h so the
// popover machinery is not pulled into every file that includes the roll.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <utility>
#include <vector>

namespace synth::ui {

class PopoverSlot;

struct GrooveState {
    GrooveState();
    ~GrooveState();
    juce::Component* panel() const; // the open Feel panel, or null
    std::unique_ptr<PopoverSlot> popover;
    std::vector<std::pair<synth::NoteId, double>> ghosts; // each moving note and where it will land
    synth::ClipId source;
    int amountPercent = 100;
};

} // namespace synth::ui
