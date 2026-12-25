#include "Timeline/Melody/VoiceTakeMelody.h"

#include <algorithm>
#include <cmath>

namespace synth::melody {

namespace {
constexpr double kMaxAnalysedSeconds = 600.0; // Convert to MIDI's cap
}

std::vector<MelodyNote> voiceTakeMelody(std::vector<PitchFrame> frames, const VoiceTakeRules& rules,
                                        MusicalScale* usedKey) {
    const double secondsPerBeat = rules.secondsPerBeat > 0.0 ? rules.secondsPerBeat : 0.5;
    // Where the take's audio starts once the round trip is taken off, and the whole beat the notes are measured from
    // so a snapped grid lines up with the timeline's.
    const double playedStart = rules.startBeat - rules.latencySeconds / secondsPerBeat;
    const double origin = std::floor(playedStart);
    const double lead = (playedStart - origin) * secondsPerBeat;
    for (auto& frame : frames)
        frame.timeSec += lead;

    MelodyOptions options;
    options.mode = rules.snap ? MelodyMode::SnapToKey : MelodyMode::AsSung;
    options.key = rules.songKey;
    options.gridBeats = rules.gridBeats;
    options.secondsPerBeat = secondsPerBeat;
    options.lengthBeats = (lead + kMaxAnalysedSeconds) / secondsPerBeat;

    auto notes = framesToMelody(std::move(frames), options, usedKey);
    // A snapped start can round to just before the take's first sample: the note starts there instead of being lost
    // to the recorder's punch-in filter.
    std::vector<MelodyNote> placed;
    for (auto note : notes) {
        note.startBeat += origin;
        if (note.startBeat < playedStart) {
            note.lengthBeats -= playedStart - note.startBeat;
            note.startBeat = playedStart;
        }
        if (note.lengthBeats > 1.0e-6)
            placed.push_back(note);
    }
    return placed;
}

std::vector<MelodyNote> clipMelody(const float* mono, int numSamples, double sampleRate, const MelodyOptions& options,
                                   double clipStartBeat, MusicalScale* usedKey) {
    VoiceTakeRules rules;
    rules.snap = options.mode == MelodyMode::SnapToKey;
    rules.songKey = options.key;
    rules.gridBeats = options.gridBeats;
    rules.secondsPerBeat = options.secondsPerBeat;
    rules.startBeat = clipStartBeat;

    std::vector<MelodyNote> notes;
    for (auto note : voiceTakeMelody(trackPitch(mono, numSamples, sampleRate), rules, usedKey)) {
        // A snapped start can round to just before the clip: keep the note, from the clip's first beat.
        note.startBeat -= clipStartBeat;
        if (note.startBeat < 0.0) {
            note.lengthBeats += note.startBeat;
            note.startBeat = 0.0;
        }
        note.lengthBeats = std::min(note.lengthBeats, options.lengthBeats - note.startBeat);
        if (note.lengthBeats > 1.0e-6)
            notes.push_back(note);
    }
    return notes;
}

} // namespace synth::melody
