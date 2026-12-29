#pragma once

#include "Timeline/DrumCellGrid.h"
#include "Timeline/DrumDensity.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <unordered_map>
#include <unordered_set>
#include <vector>

// The hits of a drum clip by cell, free of any component: a cell is one step of one row (synth::DrumCellGrid says where
// each starts), and a note belongs to the cell containing its start beat. docs/timeline/drum-machine.md.
namespace synth::ui::drumgrid {

constexpr int kNewHitVelocity = 100;
constexpr int kAccentVelocity = 127;
constexpr int kAccentThreshold = synth::kDrumAccentVelocity;
constexpr double kBeatEpsilon = 1.0e-6;

inline bool isAccent(int velocity) noexcept { return velocity >= kAccentThreshold; }

/** Whether notes placed every `neededBeats` all start on a cell of a grid with this step. */
inline bool gridHolds(double stepLengthBeats, double neededBeats) noexcept {
    const double cells = neededBeats / stepLengthBeats;
    return cells > 0.5 && std::abs(cells - std::round(cells)) < kBeatEpsilon;
}

/** A length in steps as text: "12", or "6.5" for one that ends between two steps of the grid on screen. */
inline juce::String stepCountText(double steps) {
    const double whole = std::round(steps);
    if (std::abs(steps - whole) < kBeatEpsilon)
        return juce::String(static_cast<int>(whole));
    return juce::String(steps, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".");
}

/** One note of a cell, in whole steps of the grid on screen (a cell its bar cuts short is less than one). */
struct HitBlock {
    synth::NoteId id;
    double start = 0.0; ///< where the note starts inside its cell, 0..1
    int velocity = 0;
    int repeat = 1;
    double repeatCells = 1.0; ///< how long one step of the repeat's own grid is
    double nudged = 0.0;      ///< how far its nudge moves it
};

/** The notes of `pitch` that start in cell `step`. */
struct CellHits {
    std::vector<synth::NoteId> ids;
    std::vector<HitBlock> blocks; ///< the same notes, earliest first
    int velocity = 0;             ///< the loudest of them; 0 when the cell is empty
    bool muted = false;           ///< every one of them carries the note-level mute from the piano roll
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

/** A lone hit at the start of its cell that no note stands for yet (a stroke's preview). */
inline CellHits previewHit(int velocity) {
    CellHits hits;
    hits.velocity = velocity;
    hits.blocks.push_back({{}, 0.0, velocity});
    return hits;
}

/** The nearest loudness to `loudest` the cell's loudest hit can take when every hit moves by the same amount and none
 *  leaves 1..127. */
inline int reachableLoudest(const CellHits& hits, int loudest) {
    int quietest = hits.velocity;
    for (const auto& block : hits.blocks)
        quietest = std::min(quietest, block.velocity);
    return std::clamp(loudest, 1 + hits.velocity - quietest, 127);
}

/** Moves every hit by the amount that brings the loudest to `loudest`, or as near as reachableLoudest() allows. */
inline void shiftLoudness(CellHits& hits, int loudest) {
    const int delta = reachableLoudest(hits, loudest) - hits.velocity;
    hits.velocity += delta;
    for (auto& block : hits.blocks)
        block.velocity += delta;
}

/** `cellStartBeat` is where the cell starts, from the clip's start. */
inline void addNoteToHits(CellHits& hits, const synth::MidiNote& note, double cellStartBeat, double stepLengthBeats,
                          double beatsPerBar) {
    const auto cells = [&](const synth::OwnStep& own) {
        return own.isSet() ? own.beats(beatsPerBar) / stepLengthBeats : 1.0;
    };
    const double start = (note.startBeat - cellStartBeat) / stepLengthBeats;
    hits.blocks.push_back({note.id, std::clamp(start, 0.0, 1.0), note.velocity, note.repeat, cells(note.repeatStep),
                           note.nudge * cells(note.nudgeStep)});
    if (hits.ids.empty()) {
        hits.repeatCells = cells(note.repeatStep);
        hits.nudgeCells = cells(note.nudgeStep);
        hits.offset = start;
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
inline std::unordered_map<CellKey, CellHits> buildCellIndex(const synth::Clip& clip, const synth::DrumCellGrid& cells,
                                                            double beatsPerBar) {
    std::unordered_map<CellKey, CellHits> index;
    for (const auto& note : clip.notes) {
        const int cell = cells.cellOf(note.startBeat);
        addNoteToHits(index[cellKey(note.pitch, cell)], note, cells.start(cell), cells.step(), beatsPerBar);
    }
    return index;
}

/** Drops the hits that start at or past `room` steps into the cell: a repeat in a shorter cell does not play them. */
inline void dropHitsPast(CellHits& hits, double room) {
    if (std::none_of(hits.blocks.begin(), hits.blocks.end(),
                     [room](const HitBlock& block) { return block.start >= room - kBeatEpsilon; }))
        return;
    CellHits left = hits;
    left.blocks.clear();
    left.ids.clear();
    left.velocity = 0;
    for (const auto& block : hits.blocks)
        if (block.start < room - kBeatEpsilon) {
            left.blocks.push_back(block);
            left.ids.push_back(block.id);
            left.velocity = std::max(left.velocity, block.velocity);
        }
    hits = std::move(left);
}

/** The ids of every note in `index`. */
inline std::unordered_set<std::int64_t> noteIds(const std::unordered_map<CellKey, CellHits>& index) {
    std::unordered_set<std::int64_t> ids;
    for (const auto& [key, hits] : index)
        for (const auto id : hits.ids)
            ids.insert(id.value);
    return ids;
}

inline bool holdsAny(const CellHits& hits, const std::unordered_set<std::int64_t>& ids) {
    return std::any_of(hits.ids.begin(), hits.ids.end(), [&](synth::NoteId id) { return ids.count(id.value) > 0; });
}

/** The same notes in both, at least one of them starting elsewhere: an undo or redo of a move. */
inline bool onlyMoved(const std::vector<synth::MidiNote>& before, const std::vector<synth::MidiNote>& after) {
    if (before.size() != after.size())
        return false;
    std::unordered_map<std::int64_t, double> starts;
    for (const auto& note : before)
        starts[note.id.value] = note.startBeat;
    bool moved = false;
    for (const auto& note : after) {
        const auto was = starts.find(note.id.value);
        if (was == starts.end())
            return false;
        moved = moved || was->second != note.startBeat;
    }
    return moved;
}

} // namespace synth::ui::drumgrid
