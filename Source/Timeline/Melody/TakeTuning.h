// Pitch rounding for a sung take: the take's own tuning offset (a hum that is flat or sharp all the way through) and
// the key note nearest to a fractional pitch. Pure.
#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/Melody/NoteCutter.h"

#include <vector>

namespace synth::melody {

/** Fewer notes than this say nothing about the take's tuning. */
inline constexpr int kMinTuningNotes = 4;
/** How well the notes' fractions of a semitone must agree (the resultant length of their circular mean, 0..1). */
inline constexpr double kMinTuningAgreement = 0.3;
/** A short take must agree more: random fractions of `n` notes reach an agreement of about 1/sqrt(n) by chance, so it
 *  must also be at least sqrt(this / n). */
inline constexpr double kTuningChanceBound = 2.0;

/** How far the take sits from the semitone grid, in -0.5..0.5 semitones, weighted by note length; 0 when there are
 *  too few notes or they disagree. Subtract it from a note's pitch before rounding. */
float tuningOffset(const std::vector<CutNote>& notes);

/** The note of `key` nearest to `midi`, in 0..127; ties go to the lower one. An empty key gives the nearest
 *  semitone. */
int nearestKeyPitch(const MusicalScale& key, float midi);

} // namespace synth::melody
