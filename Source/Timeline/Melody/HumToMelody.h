// The whole conversion of a hummed take to melody notes: pitch tracking, note cutting, then exact-pitch or snapped
// quantising. Pure; call it off the message thread, it costs about a second per minute of audio.
#pragma once

#include "Timeline/Melody/MelodyQuantize.h"
#include "Timeline/Melody/PitchTracker.h"

#include <vector>

namespace synth::melody {

/** The melody in the pitch frames of a whole take (the default PitchTrackerSettings): the take-wide level gate, note
 *  cutting, then quantising. The one place the note rules live: Convert to MIDI reaches it through humToMelody, and a
 *  voice track's recorded clip through the frames the live monitor tracks. */
std::vector<MelodyNote> framesToMelody(std::vector<PitchFrame> frames, const MelodyOptions& options,
                                       MusicalScale* usedKey = nullptr);

/** The melody in `numSamples` mono samples at `sampleRate`. `usedKey` receives the key snapped to (see
 *  notesToMelody). */
std::vector<MelodyNote> humToMelody(const float* mono, int numSamples, double sampleRate, const MelodyOptions& options,
                                    MusicalScale* usedKey = nullptr);

} // namespace synth::melody
