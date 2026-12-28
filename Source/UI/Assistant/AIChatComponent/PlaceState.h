#pragma once

#include "AI/PlanRevert/PlanPlacement.h"
#include <array>
#include <juce_core/juce_core.h>
#include <vector>

namespace synth {

/** Where a card's new part goes, kept with the message (or the song session) so every redraw of the card shows it. */
struct PlaceState {
    bool asks = false; // music is in the way: the card shows the choice
    planplace::Choice choice = planplace::Choice::newTrack;
    std::array<planplace::Option, 3> options; // by Choice; empty for a card restored after its Apply
    std::vector<planplace::Line> resting;     // what the apply did ("Merged into Drums"); empty until then
    bool settled = false; // the choice was worked out once, so later words in the chat change nothing
    bool picked = false;  // the person chose it, so a recalculated answer keeps it
    juce::String words;   // the request, when the message no longer stands right under it (a recalculated answer)
};

} // namespace synth
