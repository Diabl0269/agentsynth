#pragma once

#include "DrumGrid.h"
#include "UI/Layout/UIAnimation.h"
#include <map>
#include <optional>
#include <set>
#include <utility>
#include <vector>

namespace synth::ui {

/** Hits lifted from the grid, placed relative to the block's left edge so a change of grid step keeps their beats. */
struct DrumCopyBlock {
    std::vector<synth::MidiNote> notes;        ///< whole notes; startBeat counts from the block's left edge
    std::vector<std::pair<int, double>> cells; ///< the selected cells as (pitch, beats from the left edge)
    double widthBeats = 0.0;                   ///< a repeat places the next copy this far to the right
    double leftBeat = 0.0;                     ///< where the block was taken from, in beats from the clip's start
    int focusPitch = -1; ///< the focused drum when the clipboard was filled; paste moves as far as the focus has since
};

/** Where a block would land: the notes to write, the cells that receive hits and the cells to select after. */
struct DrumCopyPlan {
    std::vector<synth::MidiNote> notes; ///< startBeat from the clip's start
    std::set<drumgrid::CellKey> hitCells;
    std::set<drumgrid::CellKey> selection;
    int droppedPastRows = 0; ///< hit cells with no row to land on: above the first drum or below the last
};

/** The drum grid's selection, its clipboard and the two short fades that keep either from popping. */
struct DrumSelection {
    std::set<drumgrid::CellKey> cells;   ///< selected (pitch, step) cells, empty ones included
    std::set<drumgrid::CellKey> leaving; ///< a selection fading out
    float alpha = 1.0f;                  ///< the fade of `cells` (in) or `leaving` (out)
    AnimationDriver fade;
    int anchorPitch = 0; ///< where a Shift+arrow extension started
    int anchorStep = 0;
    std::set<drumgrid::CellKey> beforeBox; ///< what Esc gives back while a box is being dragged

    std::optional<DrumCopyBlock> clipboard;

    DrumCopyBlock drag;                                      ///< what an Option-drag carries, fixed at the press
    std::map<drumgrid::CellKey, drumgrid::CellHits> preview; ///< the copy drag's hits where they would land
    float previewAlpha = 1.0f;                               ///< below 1 only while a dropped preview fades out
    AnimationDriver previewFade;
    juce::Point<int> pointer; ///< the copy drag's pointer, for its hint
};

} // namespace synth::ui
