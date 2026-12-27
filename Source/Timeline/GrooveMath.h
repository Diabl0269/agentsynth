#pragma once

// The timing maths of swing, humanise and a clip's feel, shared by what plays (TimelineSnapshot, a drum clip's
// Swing and Humanise fields, applied at playback and never written into notes) and what the piano roll's Groove menu
// writes into the notes on purpose. One definition of "60% swing" or "100% humanise", so the two never disagree.

#include "Timeline/DrumCellGrid.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <unordered_map>
#include <utility>
#include <vector>

namespace synth::groove {

// Humanise at 100% moves a hit by up to this many grid steps either way, and its loudness by up to this many.
constexpr double kHumaniseTimingSteps = 0.08;
constexpr double kHumaniseVelocity = 24.0;

// A swing field reads 0% (straight, stored 0.5) to 100% (stored 0.75).
constexpr double swingToPercent(double swing) noexcept { return (swing - Clip::kStraightSwing) * 400.0; }
constexpr double percentToSwing(double percent) noexcept { return Clip::kStraightSwing + percent / 400.0; }

// The delay swing gives a hit starting at the clip-relative `startBeat`: every ODD step of the grid (steps counted from
// 0) is pushed later by (swing - 0.5) * 2 steps, so 0.75 puts the off-beat of a pair at 75% of it. A hit off the grid
// is untouched, and a shift that would leave the clip is dropped, so a swung hit always starts inside its clip.
inline double swingDelayBeats(double swing, double startBeat, double step, double clipLength) noexcept {
    if (swing <= Clip::kStraightSwing)
        return 0.0;
    const double index = startBeat / step;
    const double nearest = std::round(index);
    if (std::abs(index - nearest) > 1.0e-6 || (static_cast<long long>(nearest) & 1LL) == 0)
        return 0.0;
    const double delay = (swing - Clip::kStraightSwing) * 2.0 * step;
    return startBeat + delay < clipLength ? delay : 0.0;
}

// The same on a drum clip's cells. Where they start again at bar lines so does the count of steps, and a cell its bar
// cuts short is delayed by that much less, so its hit stays inside it.
inline double swingDelayBeats(double swing, double startBeat, const DrumCellGrid& cells, double clipLength) noexcept {
    if (!cells.restartsAtBars())
        return swingDelayBeats(swing, startBeat, cells.step(), clipLength);
    if (swing <= Clip::kStraightSwing || !cells.isOffBeat(startBeat))
        return 0.0;
    const double delay = (swing - Clip::kStraightSwing) * 2.0 * cells.length(cells.cellOf(startBeat));
    return startBeat + delay < clipLength ? delay : 0.0;
}

// A uniform value in [-1, 1) from 24 bits of `hash`.
inline double unitFromHash(std::uint64_t hash, int shift) noexcept {
    return static_cast<double>((hash >> shift) & 0xFFFFFFu) / 8388608.0 - 1.0;
}

// A clip's feel: how far, on average, its notes sit from each grid line, one value per grid slot of the clip.
struct Feel {
    double grid = 0.0;
    std::vector<double> offsets; // beats, slot i = the grid line at i * grid (modulo the clip's length)
    bool empty() const noexcept { return offsets.empty(); }
};

// The grid of a feel is read from the clip it is copied from (never from the roll's Snap setting): the coarsest of
// these divisions, straight first, then triplets, on which the clip's notes keep their own line and sit within
// kFeelMaxLate of a step from it.
constexpr double kFeelGrids[] = {1.0, 0.5, 0.25, 0.125};       // 1/4, 1/8, 1/16, 1/32
constexpr double kFeelTripletGrids[] = {1.0 / 3.0, 1.0 / 6.0}; // 1/8T, 1/16T
constexpr double kFeelMaxLate = 0.45;  // a note further than this share of a step from a line belongs to the next one
constexpr double kFeelTieBreak = 0.15; // a coarser grid wins unless a finer one fits this much better

// "1/4", "1/8", "1/16T": the name of a division given in beats (a quarter note is 1 beat); "" when it is none we know.
inline std::string divisionName(double beats) {
    struct Name {
        double beats;
        const char* text;
    };
    static const Name names[] = {{2.0, "1/2"},        {1.0, "1/4"},         {0.5, "1/8"},
                                 {0.25, "1/16"},      {0.125, "1/32"},      {2.0 / 3.0, "1/4T"},
                                 {1.0 / 3.0, "1/8T"}, {1.0 / 6.0, "1/16T"}, {1.0 / 12.0, "1/32T"}};
    for (const auto& n : names)
        if (std::abs(n.beats - beats) < 1.0e-6)
            return n.text;
    return {};
}

namespace detail {
// The largest share of a step any note sits from its nearest line on `grid`, or a negative number when two notes with
// different starts would share a line (then the grid cannot tell them apart).
inline double feelFit(const std::vector<double>& starts, double grid) {
    double worst = 0.0;
    std::vector<double> sorted(starts);
    std::sort(sorted.begin(), sorted.end());
    long long previousLine = 0;
    bool first = true;
    double previousStart = 0.0;
    for (const double start : sorted) {
        const long long line = std::llround(start / grid);
        if (!first && start - previousStart > 1.0e-6 && line == previousLine)
            return -1.0;
        previousLine = line;
        previousStart = start;
        first = false;
        worst = std::max(worst, std::abs(start - static_cast<double>(line) * grid) / grid);
    }
    return worst;
}
} // namespace detail

// The grid that describes `clip`'s notes best, in beats; 0 for a clip without notes.
inline double feelGridOf(const Clip& clip) {
    if (clip.notes.empty())
        return 0.0;
    std::vector<double> starts;
    for (const auto& note : clip.notes)
        starts.push_back(note.startBeat);
    std::vector<std::pair<double, double>> fits; // grid, worst share of a step; only grids that keep notes apart
    for (const double grid : kFeelGrids)
        if (const double fit = detail::feelFit(starts, grid); fit >= 0.0)
            fits.emplace_back(grid, fit);
    for (const double grid : kFeelTripletGrids)
        if (const double fit = detail::feelFit(starts, grid); fit >= 0.0)
            fits.emplace_back(grid, fit);
    if (fits.empty())
        return kFeelGrids[3];
    double best = 1.0e9;
    for (const auto& [grid, fit] : fits)
        best = std::min(best, fit);
    const double limit = std::max(best + kFeelTieBreak, 0.0);
    // The list is in the order straight coarse to fine, then triplets: the first that fits well enough wins, and a
    // straight grid always beats a triplet that fits equally.
    for (const auto& [grid, fit] : fits)
        if (fit <= limit && fit <= kFeelMaxLate)
            return grid;
    return fits.front().first;
}

inline Feel feelOf(const Clip& clip, double grid) {
    Feel feel;
    if (!(grid > 0.0) || clip.notes.empty())
        return feel;
    const auto slots = static_cast<std::size_t>(std::max(1LL, std::llround(clip.lengthBeats / grid)));
    std::vector<double> sums(slots, 0.0);
    std::vector<int> counts(slots, 0);
    for (const auto& note : clip.notes) {
        const long long line = std::llround(note.startBeat / grid);
        const auto slot = static_cast<std::size_t>(((line % (long long)slots) + (long long)slots) % (long long)slots);
        sums[slot] += note.startBeat - static_cast<double>(line) * grid;
        ++counts[slot];
    }
    feel.grid = grid;
    feel.offsets.assign(slots, 0.0);
    for (std::size_t i = 0; i < slots; ++i)
        if (counts[i] > 0)
            feel.offsets[i] = sums[i] / counts[i];
    return feel;
}

// A clip's own feel, on the grid read from its notes.
inline Feel feelOf(const Clip& clip) { return feelOf(clip, feelGridOf(clip)); }

// What the Groove menu asks for: snap to `grid` (a feel brings its own grid), then lean the notes on `swing` or on
// another clip's `feel`, then drift each by `drift` (0 to 1, the humanise scale) times `unit`, a random value in
// [-1, 1) drawn per note by the caller. `amount` (0 to 1) is how far each note travels towards that result; 0 moves
// nothing.
struct Settings {
    double grid = 0.25;
    double swing = Clip::kStraightSwing;
    double drift = 0.0;
    const Feel* feel = nullptr;
    double amount = 1.0;
};

// Where a note at `start` is asked to go, before it is known whether its line is free (see groovedStarts).
inline double groovedTarget(double start, double clipLength, const Settings& s, double unit, bool snaps) noexcept {
    const bool hasFeel = s.feel != nullptr && !s.feel->empty();
    const double grid = hasFeel ? s.feel->grid : s.grid;
    const double line = std::round(start / grid);
    const double snapped = snaps ? line * grid : start;
    double result = snapped;
    if (snaps) {
        if (hasFeel) {
            const auto slots = static_cast<long long>(s.feel->offsets.size());
            const auto slot = static_cast<std::size_t>((((long long)line % slots) + slots) % slots);
            result += s.feel->offsets[slot];
        } else {
            result += swingDelayBeats(s.swing, snapped, grid, clipLength);
        }
    }
    result += unit * kHumaniseTimingSteps * s.drift * grid;
    if (result < 0.0 || result >= clipLength)
        return std::clamp(snapped, 0.0, std::max(0.0, clipLength - 1.0e-6));
    return result;
}

// The new start of every note in `starts` (clip-relative beats, any order), one entry each, `units` being each note's
// random draw for drift. Two rules keep the edit musical whatever the grid:
//  - A note snaps to its nearest line only while it is the nearest note to that line; a second, different start that
//    would land on the same line stays where it is (so eighths on a quarter grid never pile up, and a clip off the
//    grid keeps its notes apart). Notes that share a start (a chord) snap together.
//  - Notes keep their order: a move that would carry a note onto or past its neighbour is cut short, and none ever
//    leaves the clip.
// `s.amount` scales the whole move, the snap included, so amount 0 returns `starts` unchanged.
inline std::vector<double> groovedStarts(const std::vector<double>& starts, double clipLength, const Settings& s,
                                         const std::vector<double>& units) {
    const bool hasFeel = s.feel != nullptr && !s.feel->empty();
    const double grid = hasFeel ? s.feel->grid : s.grid;
    const std::size_t n = starts.size();
    std::vector<double> result(starts);
    if (n == 0 || !(grid > 0.0))
        return result;
    const double amount = std::clamp(s.amount, 0.0, 1.0);

    // Who owns each line: the start nearest to it.
    std::vector<std::size_t> order(n);
    for (std::size_t i = 0; i < n; ++i)
        order[i] = i;
    auto distance = [&](std::size_t i) { return std::abs(starts[i] - std::round(starts[i] / grid) * grid); };
    std::stable_sort(order.begin(), order.end(),
                     [&](std::size_t a, std::size_t b) { return distance(a) < distance(b); });
    std::unordered_map<long long, double> owners; // line -> the start that owns it
    std::vector<bool> snaps(n, false);
    for (const auto i : order) {
        const long long line = std::llround(starts[i] / grid);
        const auto owner = owners.find(line);
        if (owner == owners.end()) {
            owners.emplace(line, starts[i]);
            snaps[i] = true;
        } else {
            snaps[i] = std::abs(owner->second - starts[i]) < 1.0e-6;
        }
    }
    for (std::size_t i = 0; i < n; ++i) {
        const double unit = i < units.size() ? units[i] : 0.0;
        const double target = groovedTarget(starts[i], clipLength, s, unit, snaps[i]);
        result[i] = starts[i] + amount * (target - starts[i]);
    }

    // Keep the order: walking the starts left to right, a note never lands at or before the one before it.
    std::vector<std::size_t> byStart(n);
    for (std::size_t i = 0; i < n; ++i)
        byStart[i] = i;
    std::stable_sort(byStart.begin(), byStart.end(),
                     [&](std::size_t a, std::size_t b) { return starts[a] < starts[b]; });
    constexpr double kGap = 1.0e-3;
    for (std::size_t k = 1; k < n; ++k) {
        const auto prev = byStart[k - 1];
        const auto cur = byStart[k];
        if (starts[cur] - starts[prev] < 1.0e-6) {
            result[cur] = result[prev]; // a chord moves as one
            continue;
        }
        if (result[cur] < result[prev] + kGap)
            result[cur] = result[prev] + kGap < clipLength ? result[prev] + kGap : starts[cur];
    }
    return result;
}

// One note's new start, for a caller that works note by note (the drum machine's maths and older tests).
inline double groovedStart(double start, double clipLength, const Settings& s, double unit) noexcept {
    return groovedTarget(start, clipLength, s, unit, true);
}

} // namespace synth::groove
