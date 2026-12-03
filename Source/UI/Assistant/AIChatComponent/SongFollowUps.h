#pragma once

#include "AI/SongSteps/SongSteps.h"
#include <vector>

namespace synth::songsteps {

// The app's own follow-up suggestions for a built song, used when the reply carries none: what a person might say
// next, sent as their message when pressed (FollowUpRow.h). Always three, in sentence case and plain words: a change
// request, a change to the key or the arrangement, and a question. None names a song word, so a press is read as a
// change to this song and never as a request for a new one (AIChatComponent::shouldPlanSong). Pure and
// deterministic: the same plan always gives the same three.
inline std::vector<juce::String> songFollowUps(const SongPlan& plan) {
    return {"Make it darker", plan.key.isNotEmpty() ? "Change the key" : "Add another instrument",
            plan.bpm > 0 ? "Why did you pick this tempo?" : "Why did you pick these instruments?"};
}

} // namespace synth::songsteps
