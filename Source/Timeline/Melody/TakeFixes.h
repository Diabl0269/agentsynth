// Places a kept take on the timeline with its fix settings: clean up, octave, key, grid. The one quantiser: Convert
// reaches it through notesToMelody, and a later change of settings recomputes from the same take. Pure.
#pragma once

#include "Timeline/Melody/HumTake.h"
#include "Timeline/Melody/MelodyQuantize.h"

#include <cstddef>
#include <vector>

namespace synth::melody {

inline constexpr double kJoinGapSec = 0.060;        // fragments closer than this (or overlapping) ...
inline constexpr double kJoinSemitones = 1.0;       // ... and nearer in pitch than this are one note, ...
inline constexpr double kJoinNotesSemitones = 0.5;  // ... or than this when neither is short: a semitone step is two
inline constexpr double kStrayNoteSec = 0.120;      // shorter notes are dropped by clean up
inline constexpr double kOctaveJumpSemitones = 9.0; // further than this from the median is an octave slip

/** A note of the melody and the indices into HumTake::notes it was made from. */
struct PlacedNote {
    MelodyNote note;
    std::vector<std::size_t> sources;
};

/** The take's notes under take.settings, in time order. */
std::vector<PlacedNote> placeTake(const HumTake& take);

/** The notes of placeTake, without their sources. */
std::vector<MelodyNote> takeMelody(const HumTake& take);

/** The take to keep for a conversion with `options`; in SnapToKey mode with no key the detected one is stored. */
HumTake makeHumTake(std::vector<CutNote> notes, const MelodyOptions& options);

} // namespace synth::melody
