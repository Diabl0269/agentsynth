#pragma once

#include "DrumIdeas.h"

// The numbers beside the drum Ideas sliders, and on each take: how many hits a setting means, before anything is made.
// Plain functions and one incremental counter, no component. docs/timeline/drum-machine.md#ideas.
namespace synth::ui::drumideas {

/** "Hits that play": the hits `randomize` gives on average at `density`, the kept kick and snare included. */
int expectedHits(const std::vector<synth::MidiNote>& notes, const Grid& grid, double density, bool keepKickAndSnare);

/** How `after` differs from `before` by cell (a drum and a step): the hits gained and lost. Loudness does not count. */
struct HitDiff {
    int added = 0;
    int gone = 0;
};

HitDiff diffHits(const std::vector<synth::MidiNote>& before, const std::vector<synth::MidiNote>& after,
                 const synth::DrumCellGrid& cells);

/**
 * "Hits that change": the new plus gone hits of a take, averaged over fixed seeds, for every 5% of the amount slider.
 * At least 1 and never lower than the step before. Worked out one take per `advance`, lowest amount first, so a long
 * busy clip is counted in slices; `at` answers once `ready`. An empty clip is always ready, with 0.
 */
class ChangeCounter {
public:
    static constexpr int kLevels = 21;
    static constexpr int kSeeds = 32;

    /** Starts over unless it is already counting this pattern, grid and style. */
    void reset(const std::vector<synth::MidiNote>& notes, const Grid& grid, std::optional<Style> style);
    void advance();
    bool ready(double amount) const noexcept;
    /** The count at `amount` (0..1); 0 while not ready. */
    int at(double amount) const noexcept;
    /** One take's new plus gone at `amount`: something to show at once while a long clip is still being counted. */
    int rough(double amount) const;

private:
    static int levelFor(double amount) noexcept;

    std::vector<synth::MidiNote> notes_;
    Grid grid_;
    std::optional<Style> style_;
    int table_[kLevels] = {};
    int level_ = 0;
    int seed_ = 0;
    long long sum_ = 0;
};

} // namespace synth::ui::drumideas
