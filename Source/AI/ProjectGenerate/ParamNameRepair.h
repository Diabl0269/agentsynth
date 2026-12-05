#pragma once

// A small local model often writes a real parameter under an invented name ("filterType_id", "attackDiv_id",
// "cutoff_1"). The patch validator refuses an unknown parameter name, so the whole plan fails over a spelling the
// intent is clear from. This renames such a key to the one real parameter of that module it is a spelling of.

#include <juce_core/juce_core.h>

namespace synth::projectgenerate {

/** In `root` (an edit plan, changed in place) renames each unknown parameter key of a patch node, a new track's
 *  instrument and its inserts to the real parameter id of that module when the key is that id with underscores,
 *  case, a trailing "id" or trailing digits added, and exactly one real parameter matches and is not already set.
 *  Appends one line per rename to `notes`. A key it cannot place is left for the validator to name. */
void repairInventedParamNames(juce::var& root, juce::StringArray& notes);

/** A small model's slips in the track operations of `root` (replaced by a changed copy; the caller's objects are not
 *  touched): "poly" inside "instrumentParams" moves to the op's "poly"; a second new track with the name of an earlier
 *  one gets a number ("Bass 2"). Operations that would sink the answer or build a silent part are left out: a plain
 *  "addTrack" restating a new instrument track, an "addTrack" sharing an earlier track's "instrumentId" (that track
 *  takes its name), a restated or effect-as-instrument track no clips go to, and a "writeLane" with no points. A track
 *  is only left out when no op names a track by index. One line per change in `notes`. */
void repairTrackOpSlips(juce::var& root, juce::StringArray& notes);

} // namespace synth::projectgenerate
