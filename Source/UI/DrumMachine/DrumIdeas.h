#pragma once

#include "Timeline/DrumCellGrid.h"
#include "Timeline/TimelineDoc/TimelineTypes.h"
#include <juce_core/juce_core.h>
#include <optional>
#include <utility>
#include <vector>

// The drum machine's ideas, as plain functions over a clip's notes: a starter pattern per style, three variations of
// what is there, and a randomized pattern. No component, no document, no clock: the same seed gives the same result,
// so every rule is tested without a window. docs/timeline/drum-machine.md#ideas.
namespace synth::ui::drumideas {

enum class Style { House, Techno, HipHop, Trap, DrumAndBass, Breakbeat, Rock, Funk, Disco, Reggaeton, Afrobeat, LoFi };
constexpr int kStyleCount = 12;

juce::String styleName(Style style);
Style styleAt(int index);

/** The clip being worked on: its length, the bar length and the grid's step, all in beats, and its cells when the time
 *  signature changes inside it. */
struct Grid {
    double lengthBeats = 4.0;
    double beatsPerBar = 4.0;
    double stepBeats = 0.25;
    synth::DrumCellGrid cells; ///< the default means cells of one length from the clip's start

    synth::DrumCellGrid cellGrid() const;
    /** Every bar the clip touches; the first starts before 0 when the clip starts inside it. */
    std::vector<synth::DrumCellGrid::Bar> bars() const;
};

/** The cells a style cuts a bar into: 16, or 32 for Trap's hat rolls. */
int requiredStepsPerBar(Style style) noexcept;

/** The style's one-bar pattern repeated across the clip (a bar shorter than the song's first, or cut by
 *  the clip's end, loses the end of the pattern). Sorted by start. */
std::vector<synth::MidiNote> starter(Style style, const Grid& grid);

/** A fill: a snare roll over the last beat of a bar, or a tom fill over its last two beats. */
enum class Fill { SnareRoll, TomFill };

juce::String fillName(Fill fill);
/** The note a fill is written in: its hits need a grid that holds sixteenths. */
constexpr int kFillDenominator = 16;

/**
 * `notes` with a fill added. The bars that get one are the clip's last bar, or with `everyFourthBar` bars 4, 8, 12...
 * (the last bar when the clip is under 4 bars long). In each such bar the fill's span (the last beat, or the last two)
 * loses every note except kicks (35, 36) and gets the fill's hits: a snare roll is four sixteenths on the snare
 * (loudness 60 up to 120, the last two with repeat 2), a tom fill eight sixteenths stepping down the toms (50, 48, 47,
 * 45, two steps each). A bar cut short by the clip's end keeps only the fill hits that start inside the clip.
 */
std::vector<synth::MidiNote> addFill(const std::vector<synth::MidiNote>& notes, const Grid& grid, Fill fill,
                                     bool everyFourthBar);

/** The (0-based) bars `addFill` fills for a clip of `grid`'s length. */
std::vector<int> fillBars(const Grid& grid, bool everyFourthBar);

/** A cell that a result changed: a drum (pitch) and a step of the grid. */
using ChangedCell = std::pair<int, int>;

struct Variation {
    std::vector<synth::MidiNote> notes;
    std::vector<ChangedCell> changed;
};

/**
 * One variation of `notes`: ghost hits on the snare and hats move, appear or go, the kick gets pushes, a closed hat
 * swaps for an open one, and some velocities are humanised. `amount` (0 subtle, 1 wild) scales how many changes are
 * made, per bar of the clip. A kick on a bar's first beat and the snare backbeats stay put unless amount is Wild (0.95
 * and up). With a `style` the take then leans toward that style's starter: per bar, up to 1 + round(amount * 5) of its
 * hits are added and up to half that many hits it does not have, in its drums, are dropped; only hits on a step of
 * `grid` that `notes` does not already have are added. A one-bar clip without a style gives the same take per seed as
 * it always did.
 */
Variation vary(const std::vector<synth::MidiNote>& notes, const Grid& grid, double amount, int seed,
               std::optional<Style> style = std::nullopt);

/**
 * A new pattern. `density` (0 sparse, 1 busy) scales how many hits there are. With `keepKickAndSnare` the existing
 * kick (35, 36) and snare (38, 40) notes are kept as they are and only the other drums are generated.
 */
Variation randomize(const std::vector<synth::MidiNote>& notes, const Grid& grid, double density, bool keepKickAndSnare,
                    int seed);

/** The cells whose hits differ between two note lists (a pitch and a cell of `cells`), for the changed-cell outline. */
std::vector<ChangedCell> changedCells(const std::vector<synth::MidiNote>& before,
                                      const std::vector<synth::MidiNote>& after, const synth::DrumCellGrid& cells);

bool isKick(int pitch) noexcept;
bool isSnare(int pitch) noexcept;

} // namespace synth::ui::drumideas
