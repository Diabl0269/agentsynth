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
    for (auto& note : notes)
        note.startBeat += origin;
    return notes;
}

} // namespace synth::melody
