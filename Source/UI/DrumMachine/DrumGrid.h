#pragma once

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <vector>

// The drum machine's cell arithmetic, free of any component: a cell is one step of one row, and a note belongs to the
// cell containing its start beat. docs/timeline/drum-machine.md.
namespace synth::ui::drumgrid {

constexpr int kNewHitVelocity = 100;
constexpr int kAccentVelocity = 127;
constexpr int kAccentThreshold = 120;
constexpr double kBeatEpsilon = 1.0e-6;

inline bool isAccent(int velocity) noexcept { return velocity >= kAccentThreshold; }

/** Whether notes placed every `neededBeats` all start on a cell of a grid with this step. */
inline bool gridHolds(double stepLengthBeats, double neededBeats) noexcept {
    const double cells = neededBeats / stepLengthBeats;
    return cells > 0.5 && std::abs(cells - std::round(cells)) < kBeatEpsilon;
}

/** How many cells a clip of `clipLengthBeats` spans (a partial last step counts); at least one. */
inline int stepCount(double clipLengthBeats, double stepLengthBeats) noexcept {
    return std::max(1, static_cast<int>(std::ceil(clipLengthBeats / stepLengthBeats - kBeatEpsilon)));
}

/** A length in steps as text: "12", or "6.5" for one that ends between two steps of the grid on screen. */
inline juce::String stepCountText(double steps) {
    const double whole = std::round(steps);
    if (std::abs(steps - whole) < kBeatEpsilon)
        return juce::String(static_cast<int>(whole));
    return juce::String(steps, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
}

/** The cell holding a note that starts at the clip-relative `startBeat` (floor). */
inline int cellOf(double startBeat, double stepLengthBeats) noexcept {
    return static_cast<int>(std::floor(startBeat / stepLengthBeats + kBeatEpsilon));
}

/** The notes of `pitch` that start in cell `step`. */
struct CellHits {
    std::vector<synth::NoteId> ids;
    int velocity = 0;   ///< the loudest of them; 0 when the cell is empty
    bool muted = false; ///< every one of them carries the note-level mute from the piano roll
    /** The per-hit settings of the cell's FIRST note (the lanes and marks show that one and write them to every note).
     */
    int chance = 100;
    int repeat = 1;
    bool flam = false;
    double nudge = 0.0;
    int condHit = 1;
    int condOf = 1;
    /** In cells of the grid on screen: how long one step of the repeat's and of the nudge's own grid is, and where the
        first note starts inside its cell. */
    double repeatCells = 1.0;
    double nudgeCells = 1.0;
    double offset = 0.0;

    bool empty() const noexcept { return ids.empty(); }
    bool accent() const noexcept { return isAccent(velocity); }
};

inline void addNoteToHits(CellHits& hits, const synth::MidiNote& note, double stepLengthBeats, double beatsPerBar) {
    if (hits.ids.empty()) {
        const auto cells = [&](const synth::OwnStep& own) {
            return own.isSet() ? own.beats(beatsPerBar) / stepLengthBeats : 1.0;
        };
        hits.repeatCells = cells(note.repeatStep);
        hits.nudgeCells = cells(note.nudgeStep);
        hits.offset = note.startBeat / stepLengthBeats - cellOf(note.startBeat, stepLengthBeats);
        hits.chance = note.chance;
        hits.repeat = note.repeat;
        hits.flam = note.flam;
        hits.nudge = note.nudge;
        hits.condHit = note.condHit;
        hits.condOf = note.condOf;
    }
    hits.muted = hits.ids.empty() ? note.muted : hits.muted && note.muted;
    hits.ids.push_back(note.id);
    hits.velocity = std::max(hits.velocity, note.velocity);
}

using CellKey = long long;
inline CellKey cellKey(int pitch, int step) noexcept { return static_cast<CellKey>(pitch) * 1000000 + step; }

/** Every occupied cell of the clip at once, so a paint never rescans the notes per cell. */
inline std::unordered_map<CellKey, CellHits> buildCellIndex(const synth::Clip& clip, double stepLengthBeats,
                                                            double beatsPerBar) {
    std::unordered_map<CellKey, CellHits> index;
    for (const auto& note : clip.notes)
        addNoteToHits(index[cellKey(note.pitch, cellOf(note.startBeat, stepLengthBeats))], note, stepLengthBeats,
                      beatsPerBar);
    return index;
}

} // namespace synth::ui::drumgrid
