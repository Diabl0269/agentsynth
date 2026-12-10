#pragma once

#include <juce_core/juce_core.h>
#include <utility>
#include <vector>

namespace synth::planrevert {

// Concern: adding an edit plan on top of a project that still has the tracks it built, by renaming the new ones.

struct TrackRenames {
    juce::var plan;                                             // a copy of the plan with the new tracks renamed
    std::vector<std::pair<juce::String, juce::String>> renames; // {"Bass", "Bass 2"} per renamed track, in plan order
};

/** Renames every track the plan creates (addTrack, addInstrumentTrack) whose name `existing` already holds to the
 *  lowest free "<name> <n>", and every op field that names a track the same way: placeClips and placeMidiClip "track",
 *  clearRange "tracks". A plan with no clash comes back unchanged (renames empty). */
TrackRenames renameClashingTracks(const juce::var& plan, const std::vector<juce::String>& existing);

/** "Added on top: this song's tracks were still there, so the new ones are named Bass 2, Lead 2. One Undo takes it
 *  back." Empty when nothing was renamed. */
juce::String addedOnTopNotice(const TrackRenames& renames);

} // namespace synth::planrevert
