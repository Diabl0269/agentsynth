// What a copy between a sequencer card and a clip could not take along, and the sentence that says so.
// docs/modules/drum-sequencer.md#put-in-the-song.
#pragma once

#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <juce_core/juce_core.h>

namespace synth {

/** Counted while copying. Everything at its default means the copy sounds and reads like its source. */
struct PatternCopyReport {
    int notes = 0;      ///< audible notes in the source
    int sharedStep = 0; ///< dropped: another note already had the step
    int pastEnd = 0;    ///< dropped: past the longest pattern
    int chordNotes = 0; ///< dropped: the rest of a chord the target cannot play
    int outOfScale = 0; ///< copied, but the card's scale plays them as another note

    bool longNotesCut = false;
    bool slides = false;        ///< written as overlapping notes
    bool modLane = false;       ///< a drawn Mod lane, which a clip has no place for
    bool randomChord = false;   ///< written as it plays the first time
    bool otherPatterns = false; ///< the card's other patterns hold hits too
    bool ownTempo = false;      ///< the card ran at a tempo of its own
    bool ownVariation = false;  ///< the clip's Variation differs from the card's, which all eight patterns share

    int copied() const noexcept { return notes - sharedStep - pastEnd - chordNotes; }
};

/** The toast, for example "Copied 14 of 16 notes. 2 notes shared a step."; empty when nothing was left out. */
juce::String patternCopyText(const PatternCopyReport& report);

/** A copy as a clip that starts at beat 0 and is not in any document yet. */
struct DrawnClip {
    Clip clip;
    PatternCopyReport report;
};

} // namespace synth
