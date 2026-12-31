// A Sequencer or Poly Sequencer pattern as a clip: one pass of the pattern as the card plays it. No UI, no document.
// docs/modules/sequencer-design.md#put-in-the-song.
#pragma once

#include "Modules/Sequencer/SequencerPlayer.h"
#include "PatternCopyReport.h"

namespace synth {

/** Transpose, Gate, Velocity and Chance are written into the notes, and pitches are the ones heard through `scale`.
 *  Repeat and Nudge stay settings of the note when the card's Rate is a step a clip can store, else they are drawn as
 *  notes of their own. */
DrawnClip clipFromStepPattern(const SequencerPattern& pattern, const SequencerSettings& settings,
                              const MusicalScale& scale);

} // namespace synth
