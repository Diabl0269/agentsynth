#include "Timeline/Melody/HumToMelody.h"

namespace synth::melody {

std::vector<MelodyNote> framesToMelody(std::vector<PitchFrame> frames, const MelodyOptions& options,
                                       MusicalScale* usedKey) {
    PitchTracker::applyPeakGate(frames, PitchTrackerSettings{});
    return notesToMelody(cutNotes(frames), options, usedKey);
}

std::vector<MelodyNote> humToMelody(const float* mono, int numSamples, double sampleRate, const MelodyOptions& options,
                                    MusicalScale* usedKey) {
    return framesToMelody(trackPitch(mono, numSamples, sampleRate), options, usedKey);
}

} // namespace synth::melody
