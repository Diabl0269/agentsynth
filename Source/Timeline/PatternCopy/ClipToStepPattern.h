// A clip as a Sequencer or Poly Sequencer pattern: the Rate and Steps that hold it best, and one note or named chord a
// step. No UI, no document. docs/modules/sequencer-design.md#put-in-the-song.
#pragma once

#include "Modules/Sequencer/SequencerPattern.h"
#include "Music/MusicalScale.h"
#include "PatternCopyReport.h"

namespace synth {

struct StepPatternDraft {
    SequencerPattern pattern;
    int steps = 8;
    int rateIndex = 0; ///< into envelopeNoteDivisions()
    PatternCopyReport report;
};

struct StepPatternTarget {
    bool poly = false;
    int rateIndex = 0;        ///< the card's Rate now, kept when it holds the clip as well as the best other one
    SequencerPattern current; ///< its seed, own scale and Mod lane stay
    MusicalScale scale;       ///< what the card plays through
};

/** Written for Transpose 0 and Gate, Velocity and Chance at 100%, so the caller sets those with the pattern. */
StepPatternDraft stepPatternFromClip(const Clip& clip, double beatsPerBar, const StepPatternTarget& target);

} // namespace synth
