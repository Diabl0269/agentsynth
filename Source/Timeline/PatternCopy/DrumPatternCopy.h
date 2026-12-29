// A Drum Sequencer pattern as a clip, and a clip as a Drum Sequencer pattern. No UI, no document.
// docs/modules/drum-sequencer.md#put-in-the-song.
#pragma once

#include "Modules/DrumSequencer/DrumSequencerBank.h"
#include "PatternCopyReport.h"

namespace synth {

/** The card's knobs for the whole beat. A clip has no such knobs, so a copy folds them into each drum's own amounts. */
struct DrumBeatKnobs {
    double density = kDrumDensityAsDrawn;
    double chance = 1.0;
    double variation = 0.0;
    double swing = 0.0; ///< 0..1, on top of the drawn swing
};

/** The pattern as the card plays it: every hit with its settings, and the knobs folded in. Steps become note lengths,
 *  so the clip sounds the same whatever the song's time signature. */
DrawnClip clipFromDrumPattern(const DrumSequencerPattern& pattern, const DrumBeatKnobs& knobs);

struct DrumPatternDraft {
    DrumSequencerPattern pattern;
    PatternCopyReport report;
};

/** The clip as a pattern. Hits off the grid become Nudge, a second hit of one drum in a step joins the first. `knobs`
 *  are the target card's: they act on all eight patterns and stay, so their effect is taken out of the drums. */
DrumPatternDraft drumPatternFromClip(const Clip& clip, double beatsPerBar, const DrumBeatKnobs& knobs);

} // namespace synth
