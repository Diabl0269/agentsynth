#include "Timeline/Melody/MelodyQuantize.h"

#include "Music/SongKey.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synth::melody {

namespace {

int nearestPitch(float midi) { return std::clamp((int)std::lround((double)midi), 0, 127); }

// Loudness -45..-12 dBFS onto velocity 60..120.
int velocityFor(float rmsDb) {
    const double t = std::clamp(((double)rmsDb + 45.0) / 33.0, 0.0, 1.0);
    return (int)std::lround(60.0 + t * 60.0);
}

double snapToGrid(double beat, double grid) { return std::round(beat / grid) * grid; }

double beatAt(const MelodyOptions& options, double seconds) {
    return options.beatAtSeconds ? options.beatAtSeconds(seconds) : seconds / options.secondsPerBeat;
}

std::vector<MelodyNote> asSung(const std::vector<CutNote>& notes, const MelodyOptions& options) {
    std::vector<MelodyNote> result;
    for (const auto& note : notes) {
        const double start = std::max(0.0, beatAt(options, note.startSec));
        const double end = std::min(options.lengthBeats, beatAt(options, note.endSec));
        if (end - start <= 1.0e-6)
            continue;
        result.push_back({start, end - start, nearestPitch(note.midi), velocityFor(note.rmsDb)});
    }
    return result;
}

// Starts and ends on the grid, at least one step long, one voice: a note that runs into the next one's start is
// trimmed to it, and two that snap onto one step are spread to consecutive steps.
std::vector<MelodyNote> snapped(const std::vector<CutNote>& notes, const MelodyOptions& options,
                                const MusicalScale& key) {
    const double grid = options.gridBeats > 0.0 ? options.gridBeats : 0.25;
    std::vector<MelodyNote> result;
    for (const auto& note : notes) {
        const double start = snapToGrid(beatAt(options, note.startSec), grid);
        double end = snapToGrid(beatAt(options, note.endSec), grid);
        end = std::max(end, start + grid);
        result.push_back({std::max(0.0, start), end - std::max(0.0, start), key.snapPitch(nearestPitch(note.midi)),
                          velocityFor(note.rmsDb)});
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const MelodyNote& a, const MelodyNote& b) { return a.startBeat < b.startBeat; });
    // Two quick notes can snap onto the same step: push the later one to the next free step so no sung note is
    // lost (it is dropped below only if no step is left before the clip ends).
    for (std::size_t i = 1; i < result.size(); ++i) {
        if (result[i].startBeat < result[i - 1].startBeat + grid - 1.0e-9) {
            const double end = result[i].startBeat + result[i].lengthBeats;
            result[i].startBeat = result[i - 1].startBeat + grid;
            result[i].lengthBeats = std::max(grid, end - result[i].startBeat);
        }
    }
    std::vector<MelodyNote> voice;
    for (std::size_t i = 0; i < result.size(); ++i) {
        auto note = result[i];
        if (i + 1 < result.size())
            note.lengthBeats = std::min(note.lengthBeats, result[i + 1].startBeat - note.startBeat);
        note.lengthBeats = std::min(note.lengthBeats, options.lengthBeats - note.startBeat);
        if (note.lengthBeats > 1.0e-6)
            voice.push_back(note);
    }
    return voice;
}

} // namespace

MusicalScale detectHumKey(const std::vector<CutNote>& notes) {
    std::array<double, 12> weights{};
    for (const auto& note : notes)
        weights[(size_t)(nearestPitch(note.midi) % 12)] += std::max(0.0, note.endSec - note.startSec);
    return detectKey(weights).value_or(MusicalScale{});
}

std::vector<MelodyNote> notesToMelody(const std::vector<CutNote>& notes, const MelodyOptions& options,
                                      MusicalScale* usedKey) {
    if (options.mode == MelodyMode::AsSung)
        return asSung(notes, options);
    const MusicalScale key = options.key.has_value() ? *options.key : detectHumKey(notes);
    if (usedKey != nullptr)
        *usedKey = key;
    return snapped(notes, options, key);
}

} // namespace synth::melody
