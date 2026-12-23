#pragma once

// The timing maths of swing, humanise and a clip's feel, shared by what plays (TimelineSnapshot, a drum clip's
// Swing and Humanise fields, applied at playback and never written into notes) and what the piano roll's Groove menu
// writes into the notes on purpose. One definition of "60% swing" or "100% humanise", so the two never disagree.

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <algorithm>
#include <cmath>
#include <cstdint>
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

// What the Groove menu asks for: snap to `grid`, then lean the notes on `swing` or on another clip's `feel`, then drift
// each by `drift` (0 to 1, the humanise scale) times `unit`, a random value in [-1, 1) drawn per note by the caller.
struct Settings {
    double grid = 0.25;
    double swing = Clip::kStraightSwing;
    double drift = 0.0;
    const Feel* feel = nullptr;
};

inline double groovedStart(double start, double clipLength, const Settings& s, double unit) noexcept {
    const double line = std::round(start / s.grid);
    const double snapped = line * s.grid;
    double result = snapped;
    if (s.feel != nullptr && !s.feel->empty()) {
        const auto slots = static_cast<long long>(s.feel->offsets.size());
        const auto slot = static_cast<std::size_t>((((long long)line % slots) + slots) % slots);
        result += s.feel->offsets[slot];
    } else {
        result += swingDelayBeats(s.swing, snapped, s.grid, clipLength);
    }
    result += unit * kHumaniseTimingSteps * s.drift * s.grid;
    if (result < 0.0 || result >= clipLength)
        return std::clamp(snapped, 0.0, std::max(0.0, clipLength - 1.0e-6));
    return result;
}

} // namespace synth::groove
