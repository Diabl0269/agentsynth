#pragma once

#include "DrumIdeas.h"

// What DrumIdeas.cpp and DrumIdeasCounts.cpp share: the odds a randomized pattern is drawn from, and a variation
// without its changed cells. Not for use outside the two.
namespace synth::ui::drumideas::detail {

/** One drum's chances: at a bar's start, on the other quarter notes, the off-beat eighths and the other sixteenths. */
struct RowOdds {
    int pitch;
    double downbeat;
    double beat;
    double eighth;
    double sixteenth;
    int velocity;
};

/** The drums `randomize` draws, in the order it draws them; without the kick and snare rows when those are kept. */
std::vector<RowOdds> randomRows(double density, bool keepKickAndSnare);

/** The chance that `row` plays on the step that starts at `startBeat`. */
double stepChance(const RowOdds& row, const Grid& grid, double startBeat, double density);

/** The notes of `vary`, without working out which cells changed. */
std::vector<synth::MidiNote> varyNotes(const std::vector<synth::MidiNote>& notes, const Grid& grid, double amount,
                                       int seed, std::optional<Style> style);

} // namespace synth::ui::drumideas::detail
