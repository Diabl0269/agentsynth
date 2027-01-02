#pragma once

// What the piano roll keeps for its Groove chip's panel: the popover, the dashed ghosts it draws while that is open,
// the moves they stand for, and the choice last used (offered again next time). Kept out of PianoRollComponent.h so the
// popover machinery is not pulled into every file that includes the roll.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UI/PianoRoll/Groove/GrooveGhosts.h"
#include "UI/PianoRoll/Groove/GroovePanel.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <map>
#include <memory>

namespace synth::ui {

class PopoverSlot;

struct GrooveState {
    explicit GrooveState(juce::Component& roll);
    ~GrooveState();
    GroovePanel* panel() const; // the open Groove panel, or null

    std::unique_ptr<PopoverSlot> popover;
    GrooveGhosts ghosts;
    std::map<synth::NoteId, double> units; // each note's random draw for drift, one draw per opening of the panel
    NoteMoves moves;                       // what the panel offers now: drawn, played and applied, all from here
    GrooveChoice choice;
    synth::ClipId source; // choice.source, as the clip it stood for
};

} // namespace synth::ui
