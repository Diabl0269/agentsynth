#pragma once

// The lane grid's geometry as pure functions over cell sizes, so the live card, the Edit Layout drag preview and the
// tests all read one set of numbers: the shape of a grid (its band, each lane's columns and width), where every cell
// sits, and how far a cell may be nudged from its packed place. The plan-aware side is in CardBodyLanes.cpp.
// docs/layout/module-card-layout.md#lane-presentation.

#include "UI/Graph/CardBody/CardBodyLanes.h"
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::cardbody {

/** The most a stored nudge moves a cell off its packed place, in px either way. */
inline constexpr int kLaneNudgeMax = 8;
/** What a nudged cell keeps clear of its neighbours' content, a lane hairline, a lane title and the card edge: two
 *  outline rooms (7 px each) and a pixel. */
inline constexpr int kLaneNudgeClear = 15;

/** One cell as the packer sees it. */
struct LaneCellShape {
    int width = 0;
    int height = 0; ///< Its slot in a column: the cell and the kLaneCellGap under it.
    bool small = false;
    bool pill = false;
    /** Kept out of the columns: placed under them, centred, the block of both centred in the band. */
    bool under = false;
};

/** One lane: its cells in order, then (filled by shapeLaneGrid) the columns they pack into. */
struct LaneShape {
    std::vector<LaneCellShape> cells;
    bool out = false;
    /** Packs against the whole band (as the Out lane does) and stacks each column from the band's top, but never grows
     *  the band. */
    bool fullBand = false;
    bool titled = false;
    int titleWidth = 0;
    std::vector<std::vector<int>> columns; ///< Cell indices per column, top to bottom.
    std::vector<int> columnWidths;
    std::vector<int> underCells; ///< Indices of the `under` cells, top to bottom.
    int content = 0;             ///< The columns, the under cells or the title, whichever is widest.
};

/** A grid's lanes in their final left-to-right order (the Out lane last) and the band they share. */
struct LaneGridShape {
    std::vector<LaneShape> lanes;
    int band = kLaneStackBand;
    bool titled = false;
};

/** Packs `lanes` (already in left-to-right order) into a grid: the band is two knob cells high, grown by the tallest
 *  control, by the Out lane's stacked small knobs or by a lane's columns and the cells under them, and shrunk to the
 *  tallest cell when no column stacks two. */
LaneGridShape shapeLaneGrid(std::vector<LaneShape> lanes);

/** What each lane needs: its content and kLaneClear beside each hairline it has. */
std::vector<int> laneNeeds(const LaneGridShape& grid);
/** The width the lanes, their clear space and their hairlines take together. */
int laneGridWidthNeeded(const LaneGridShape& grid);

/** Px a cell may move each way from its packed place before it comes within kLaneNudgeClear of something. */
struct LaneNudgeSlack {
    int left = 0;
    int right = 0;
    int up = 0;
    int down = 0;
};

/** Where one cell sits. */
struct LaneCellPlace {
    int lane = 0;   ///< Index into the grid's lanes.
    int index = 0;  ///< Index into that lane's cells.
    int column = 0; ///< Its column (an under cell: one past the last), and its place in it from the top.
    int row = 0;
    juce::Rectangle<int> rect; ///< The cell's box (the slot less the gap under it), packed, before any nudge.
    LaneNudgeSlack slack;
};

/** Every lane's slot and every cell's place for a grid whose top-left is (contentX, y) in `contentW`. */
struct LaneGridPlace {
    int titleBand = 0;
    int band = 0;
    std::vector<juce::Rectangle<int>> slots;       ///< Each lane's width and full height, hairline excluded.
    std::vector<juce::Rectangle<int>> usable;      ///< Each slot less the clear space beside its hairlines.
    std::vector<std::vector<LaneCellPlace>> cells; ///< Per lane, by cell index.
};

/** The one placement of a lane grid: spare width is shared evenly among the lanes, each lane's columns are centred in
 *  its usable width and each column's block is centred in the band (a full-band lane's starts at its top; a lane with
 *  under cells centres the columns and those cells as one block). A nudge is not applied here. */
LaneGridPlace placeLaneGrid(const LaneGridShape& grid, int contentX, int contentW, int y);

/** `nudge` clamped per axis to `slack` and to +-`cap`. */
juce::Point<int> clampLaneNudge(const LaneNudgeSlack& slack, juce::Point<int> nudge, int cap = kLaneNudgeMax);

} // namespace synth::cardbody
