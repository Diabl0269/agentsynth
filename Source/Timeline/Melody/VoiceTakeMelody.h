// The notes of a voice track's recorded take: the take's pitch frames run through the same rules as Convert to MIDI
// (framesToMelody), then placed on the timeline. Pure; no document types.
#pragma once

#include "Timeline/Melody/HumToMelody.h"

#include <optional>
#include <vector>

namespace synth::melody {

struct VoiceTakeRules {
    bool snap = false;                   // false = exact pitch
    std::optional<MusicalScale> songKey; // snapping to it; empty = detect the key from the notes
    double gridBeats = 0.25;
    double secondsPerBeat = 0.5; // the tempo when the take started
    double startBeat = 0.0;      // the transport beat of the take's first sample
    double latencySeconds = 0.0; // input-to-speaker round trip: the take lands this much earlier, as an audio take does
};

/** The take's notes in absolute timeline beats. Snapped starts and ends fall on whole-beat-aligned grid lines. Notes
 *  longer than Convert's analysed audio cap (600 s) are cut. `usedKey` as in notesToMelody. */
std::vector<MelodyNote> voiceTakeMelody(std::vector<PitchFrame> frames, const VoiceTakeRules& rules,
                                        MusicalScale* usedKey = nullptr);

/** The melody Convert to MIDI finds in `numSamples` mono samples that play from timeline beat `clipStartBeat`: the same
 *  tracker, note rules and timeline-aligned grid as a voice take (voiceTakeMelody), so a take's clip and its converted
 *  audio agree. Notes are in beats from the clip's start, clamped to 0..options.lengthBeats. */
std::vector<MelodyNote> clipMelody(const float* mono, int numSamples, double sampleRate, const MelodyOptions& options,
                                   double clipStartBeat, MusicalScale* usedKey = nullptr);

} // namespace synth::melody
