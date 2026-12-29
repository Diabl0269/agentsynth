// The take a hummed MIDI clip keeps: the cut notes with their pitch as sung, the tempo they were placed with and the
// fix settings. Every fix is recomputed from this, so changing a setting never degrades the notes. Pure data.
#pragma once

#include "Music/MusicalScale.h"
#include "Timeline/Melody/NoteCutter.h"

#include <algorithm>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

namespace synth::melody {

/** The fixes applied to a take, in this order: clean up, octave, key, grid. */
struct TakeFixSettings {
    bool correctTuning = true;       // with a key: take out the take's own tuning offset before snapping
    bool cleanUp = false;            // join fragments, then drop strays
    bool fixOctaves = false;         // bring far-off notes back by whole octaves
    std::optional<MusicalScale> key; // snap pitches to this key; empty = the nearest semitone
    double gridBeats = 0.25;         // the grid step
    double gridAmount = 0.0;         // 0 = as sung, 1 = on the grid

    bool operator==(const TakeFixSettings&) const = default;
};

struct HumTake {
    std::vector<CutNote> notes; // seconds / secondsPerBeat is the beat, so not audio time if the tempo changed
    double secondsPerBeat = 0.5;
    double lengthBeats = 4.0; // the length the notes were clamped to at conversion, not the clip's current one
    TakeFixSettings settings;
    /** Each note's (start, end) in seconds of audio, kept only where `notes` are not: empty, or one per note. */
    std::vector<std::pair<double, double>> heard;

    /** Note `i`'s start and end in seconds as heard. */
    std::pair<double, double> heardSpan(std::size_t i) const {
        return i < heard.size() ? heard[i] : std::pair{notes[i].startSec, notes[i].endSec};
    }

    bool operator==(const HumTake& other) const {
        const auto same = [](const CutNote& a, const CutNote& b) {
            return a.startSec == b.startSec && a.endSec == b.endSec && a.midi == b.midi && a.rmsDb == b.rmsDb;
        };
        return secondsPerBeat == other.secondsPerBeat && lengthBeats == other.lengthBeats &&
               settings == other.settings && heard == other.heard &&
               std::equal(notes.begin(), notes.end(), other.notes.begin(), other.notes.end(), same);
    }
};

/** Equal by value: both absent, or the same take. Clips share one immutable take between copies. */
inline bool sameTake(const std::shared_ptr<const HumTake>& a, const std::shared_ptr<const HumTake>& b) {
    return a == b || (a != nullptr && b != nullptr && *a == *b);
}

} // namespace synth::melody
