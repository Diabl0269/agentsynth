#pragma once

#include "DrumGrid.h"
#include <juce_core/juce_core.h>

namespace synth::ui {

/**
 * What a grid cell shows about its hit beyond the loudness fill, as plain state a test can read and a painter can
 * draw (`DrumMachineComponent::paintCellMarks`). Chance below 100 dims the fill and adds a "%" mark; repeat above 1
 * draws that many ticks across the part of the cell the repeats fill; a flam draws a grace tick at the left; a
 * condition other than always writes "2/4" (a dot when the cell is too narrow); a hit that plays off its cell start (an
 * odd step under swing, or a nudge) gets a tick where it plays; a cell holding more than one note (a coarser grid than
 * the notes were made on) shows how many in a corner. docs/timeline/drum-machine.md#grid-marks.
 */
struct DrumCellMarks {
    bool dimmed = false;
    int repeatTicks = 0;     ///< 0 when the hit plays once
    float repeatFrom = 0.0f; ///< where in the cell the repeats start (a note between two steps of the grid on screen)
    float repeatSpan = 1.0f; ///< the share of the cell the repeats fill (less on a grid coarser than their own)
    bool flam = false;
    juce::String condition; ///< "2/4", empty for always
    bool playsOffStart = false;
    int stacked = 0;         ///< how many notes the cell holds when that is more than one, else 0
    double playOffset = 0.0; ///< where the hit plays, in cells from the cell's start (swing and nudge included)

    bool any() const noexcept {
        return dimmed || repeatTicks > 1 || flam || condition.isNotEmpty() || playsOffStart || stacked > 1;
    }
};

/** `swungCells` is the delay swing gives the hit, in cells of the grid on screen. */
inline DrumCellMarks describeCellMarks(const drumgrid::CellHits& hits, double swungCells) {
    DrumCellMarks marks;
    if (hits.empty())
        return marks;
    marks.dimmed = hits.chance < 100;
    marks.stacked = hits.ids.size() > 1 ? static_cast<int>(hits.ids.size()) : 0;
    marks.repeatTicks = hits.repeat > 1 ? hits.repeat : 0;
    marks.repeatFrom = static_cast<float>(std::clamp(hits.offset, 0.0, 1.0));
    marks.repeatSpan = std::min(1.0f - marks.repeatFrom, static_cast<float>(hits.repeatCells));
    marks.flam = hits.flam;
    if (hits.condOf > 1)
        marks.condition = juce::String(hits.condHit) + "/" + juce::String(hits.condOf);
    const double moved = swungCells + hits.nudge * hits.nudgeCells;
    marks.playsOffStart = std::abs(moved) > 1.0e-9;
    marks.playOffset = marks.playsOffStart ? hits.offset + moved : 0.0;
    return marks;
}

} // namespace synth::ui
