#include "Timeline/Melody/TakeFixes.h"

#include "Timeline/Melody/TakeTuning.h"

#include <algorithm>
#include <cmath>

namespace synth::melody {

namespace {

struct Fragment {
    CutNote cut;
    std::vector<std::size_t> sources;
    double heardStart = 0.0, heardEnd = 0.0; // seconds of audio, which clean up's thresholds are measured in
};

double lengthOf(const CutNote& note) { return std::max(0.0, note.endSec - note.startSec); }

// Loudness -45..-12 dBFS onto velocity 60..120.
int velocityFor(float rmsDb) {
    const double t = std::clamp(((double)rmsDb + 45.0) / 33.0, 0.0, 1.0);
    return (int)std::lround(60.0 + t * 60.0);
}

double heardLengthOf(const Fragment& f) { return std::max(0.0, f.heardEnd - f.heardStart); }

// How near in pitch two pieces must be to be one note. A sung semitone step is often a little under a semitone.
double joinLimit(const Fragment& a, const Fragment& b) {
    return std::min(heardLengthOf(a), heardLengthOf(b)) < kStrayNoteSec ? kJoinSemitones : kJoinNotesSemitones;
}

// Joins fragments of one note (length-weighted pitch and level), then drops what is still too short to be one.
std::vector<Fragment> cleanedUp(const std::vector<Fragment>& notes) {
    std::vector<Fragment> joined;
    for (const auto& next : notes) {
        if (!joined.empty()) {
            auto& last = joined.back();
            if (next.heardStart - last.heardEnd < kJoinGapSec &&
                std::abs((double)next.cut.midi - (double)last.cut.midi) < joinLimit(last, next)) {
                const double a = lengthOf(last.cut), b = lengthOf(next.cut);
                if (a + b > 0.0) {
                    last.cut.midi = (float)((a * last.cut.midi + b * next.cut.midi) / (a + b));
                    last.cut.rmsDb = (float)((a * last.cut.rmsDb + b * next.cut.rmsDb) / (a + b));
                }
                last.cut.endSec = std::max(last.cut.endSec, next.cut.endSec);
                last.heardEnd = std::max(last.heardEnd, next.heardEnd);
                last.sources.insert(last.sources.end(), next.sources.begin(), next.sources.end());
                continue;
            }
        }
        joined.push_back(next);
    }
    joined.erase(std::remove_if(joined.begin(), joined.end(),
                                [](const Fragment& f) { return heardLengthOf(f) < kStrayNoteSec; }),
                 joined.end());
    return joined;
}

void foldOctaves(std::vector<Fragment>& notes) {
    if (notes.empty())
        return;
    std::vector<float> pitches;
    for (const auto& note : notes)
        pitches.push_back(note.cut.midi);
    std::sort(pitches.begin(), pitches.end());
    const auto n = pitches.size();
    const double median = 0.5 * ((double)pitches[(n - 1) / 2] + (double)pitches[n / 2]);
    for (auto& note : notes) {
        const double away = (double)note.cut.midi - median;
        if (std::abs(away) > kOctaveJumpSemitones)
            note.cut.midi = (float)((double)note.cut.midi - 12.0 * std::round(away / 12.0));
    }
}

int pitchFor(float midi, const TakeFixSettings& settings) {
    if (settings.key.has_value())
        return nearestKeyPitch(*settings.key, midi);
    return std::clamp((int)std::lround((double)midi), 0, 127);
}

// Starts and ends where the singer put them, clamped to the take's length.
std::vector<PlacedNote> asSung(const std::vector<Fragment>& notes, const HumTake& take, float offset) {
    std::vector<PlacedNote> result;
    for (const auto& note : notes) {
        const double start = std::max(0.0, note.cut.startSec / take.secondsPerBeat);
        const double end = std::min(take.lengthBeats, note.cut.endSec / take.secondsPerBeat);
        if (end - start <= 1.0e-6)
            continue;
        result.push_back(
            {{start, end - start, pitchFor(note.cut.midi - offset, take.settings), velocityFor(note.cut.rmsDb)},
             note.sources});
    }
    return result;
}

// Starts and ends on the grid, at least one step long, one voice: a note that runs into the next one's start is
// trimmed to it, and two that snap onto one step are spread to consecutive steps.
std::vector<PlacedNote> onGrid(const std::vector<Fragment>& notes, const HumTake& take, float offset) {
    const double grid = take.settings.gridBeats > 0.0 ? take.settings.gridBeats : 0.25;
    const auto snap = [grid](double beat) { return std::round(beat / grid) * grid; };
    std::vector<PlacedNote> result;
    for (const auto& note : notes) {
        const double start = snap(note.cut.startSec / take.secondsPerBeat);
        const double end = std::max(snap(note.cut.endSec / take.secondsPerBeat), start + grid);
        result.push_back({{std::max(0.0, start), end - std::max(0.0, start),
                           pitchFor(note.cut.midi - offset, take.settings), velocityFor(note.cut.rmsDb)},
                          note.sources});
    }
    std::stable_sort(result.begin(), result.end(),
                     [](const PlacedNote& a, const PlacedNote& b) { return a.note.startBeat < b.note.startBeat; });
    // Two quick notes can snap onto the same step: push the later one to the next free step so no sung note is
    // lost (it is dropped below only if no step is left before the take ends).
    for (std::size_t i = 1; i < result.size(); ++i) {
        auto& note = result[i].note;
        const auto& previous = result[i - 1].note;
        if (note.startBeat < previous.startBeat + grid - 1.0e-9) {
            const double end = note.startBeat + note.lengthBeats;
            note.startBeat = previous.startBeat + grid;
            note.lengthBeats = std::max(grid, end - note.startBeat);
        }
    }
    std::vector<PlacedNote> voice;
    for (std::size_t i = 0; i < result.size(); ++i) {
        auto placed = result[i];
        if (i + 1 < result.size())
            placed.note.lengthBeats =
                std::min(placed.note.lengthBeats, result[i + 1].note.startBeat - placed.note.startBeat);
        placed.note.lengthBeats = std::min(placed.note.lengthBeats, take.lengthBeats - placed.note.startBeat);
        if (placed.note.lengthBeats > 1.0e-6)
            voice.push_back(placed);
    }
    return voice;
}

// Part of the way to the grid: each note's edges move `amount` of the distance from where it was sung.
void easeTowardsSung(std::vector<PlacedNote>& snapped, const HumTake& take, double amount) {
    for (auto& placed : snapped) {
        const auto& first = take.notes[placed.sources.front()];
        const auto& last = take.notes[placed.sources.back()];
        const double sungStart = std::max(0.0, first.startSec / take.secondsPerBeat);
        const double sungEnd = std::min(take.lengthBeats, last.endSec / take.secondsPerBeat);
        const double start = sungStart + amount * (placed.note.startBeat - sungStart);
        const double end = sungEnd + amount * (placed.note.startBeat + placed.note.lengthBeats - sungEnd);
        placed.note.startBeat = start;
        placed.note.lengthBeats = std::max(1.0e-3, end - start);
    }
}

} // namespace

std::vector<PlacedNote> placeTake(const HumTake& take) {
    std::vector<Fragment> notes;
    for (std::size_t i = 0; i < take.notes.size(); ++i) {
        const auto [start, end] = take.heardSpan(i);
        notes.push_back({take.notes[i], {i}, start, end});
    }
    if (take.settings.cleanUp)
        notes = cleanedUp(notes);
    if (take.settings.fixOctaves)
        foldOctaves(notes);
    // From the kept notes, not the cleaned ones, so switching a fix never moves the take's tuning.
    // Only with a key: as sung, each note is rounded on its own.
    const bool correct = take.settings.correctTuning && take.settings.key.has_value();
    const float offset = correct ? tuningOffset(take.notes) : 0.0f;
    const double amount = std::clamp(take.settings.gridAmount, 0.0, 1.0);
    if (amount <= 0.0)
        return asSung(notes, take, offset);
    auto placed = onGrid(notes, take, offset);
    if (amount < 1.0)
        easeTowardsSung(placed, take, amount);
    return placed;
}

std::vector<MelodyNote> takeMelody(const HumTake& take) {
    std::vector<MelodyNote> result;
    for (const auto& placed : placeTake(take))
        result.push_back(placed.note);
    return result;
}

HumTake makeHumTake(std::vector<CutNote> notes, const MelodyOptions& options) {
    HumTake take;
    take.secondsPerBeat = options.secondsPerBeat;
    take.lengthBeats = options.lengthBeats;
    if (options.gridBeats > 0.0)
        take.settings.gridBeats = options.gridBeats;
    // The take holds the notes as the audio is heard, so a later change of settings keeps the shift.
    for (auto& note : notes)
        note.midi += (float)options.transposeSemitones;
    if (options.mode == MelodyMode::SnapToKey) {
        take.settings.key = options.key.has_value() ? *options.key : detectHumKey(notes);
        take.settings.gridAmount = 1.0;
    }
    // Where the tempo changes under the audio, the note times are stretched so that seconds / secondsPerBeat is the
    // beat each was heard on, and every later fix places them there too. After the key, which weighs real durations.
    if (options.beatAtSeconds)
        for (auto& note : notes) {
            take.heard.emplace_back(note.startSec, note.endSec);
            // A tempo map's round trip can land a hair before 0, which the saved form refuses.
            note.startSec = std::max(0.0, options.beatAtSeconds(note.startSec) * options.secondsPerBeat);
            note.endSec = options.beatAtSeconds(note.endSec) * options.secondsPerBeat;
        }
    take.notes = std::move(notes);
    return take;
}

} // namespace synth::melody
