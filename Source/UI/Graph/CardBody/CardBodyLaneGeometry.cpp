// CardBodyLaneGeometry.cpp -- the lane grid's pure geometry. A lane packs its cells into columns of a band (a column is
// filled top to bottom while the next cell fits, its block centred in the band), lanes share the spare width evenly,
// and a lane's columns are centred in what is left of its slot after the clear space beside its hairlines. The slack of
// a cell (how far it may be nudged) is measured from its packed box to the nearest thing in each direction: a hairline,
// the title rule, the band's edge or the card's edge are fixed and give their whole distance beyond kLaneNudgeClear; a
// neighbouring cell may move too, so it gives half of its distance, and two nudged neighbours never close the gap.
#include "CardBodyLaneGeometry.h"
#include <algorithm>
#include <numeric>

namespace synth::cardbody {

namespace {

// The height a lane's cells are packed against: the band, but for a lane of ordinary cells never more than two knob
// cells (or its tallest cell) need, so the Out lane's taller band does not make a fader stack under a knob. A full-band
// lane (small knobs, as the Out lane's) packs against the whole band.
int packBandOf(const LaneShape& lane, int band) {
    if (lane.out || lane.fullBand)
        return band;
    int tallest = kLaneStackBand;
    for (const auto& cell : lane.cells)
        tallest = std::max(tallest, cell.height - kLaneCellGap);
    return std::min(band, tallest);
}

// The cells that pack into columns, by index into the lane's cells.
std::vector<int> columnCellsOf(const LaneShape& lane) {
    std::vector<int> indices;
    for (int i = 0; i < (int)lane.cells.size(); ++i)
        if (!lane.cells[(size_t)i].under)
            indices.push_back(i);
    return indices;
}

std::vector<int> heightsOf(const LaneShape& lane, const std::vector<int>& indices) {
    std::vector<int> heights;
    for (int i : indices)
        heights.push_back(lane.cells[(size_t)i].height);
    return heights;
}

// A column's cells stacked, without the gap under the last one.
int stackHeight(const LaneShape& lane, const std::vector<int>& indices) {
    int height = 0;
    for (int i : indices)
        height += lane.cells[(size_t)i].height;
    return indices.empty() ? 0 : height - kLaneCellGap;
}

int tallestColumn(const LaneShape& lane) {
    int tallest = 0;
    for (const auto& column : lane.columns)
        tallest = std::max(tallest, stackHeight(lane, column));
    return tallest;
}

// The columns and the cells under them as one block: the columns, a gap, then the under cells stacked.
int blockHeight(const LaneShape& lane) {
    const int under = stackHeight(lane, lane.underCells);
    return tallestColumn(lane) + (under > 0 ? kLaneCellGap + under : 0);
}

void growBand(LaneGridShape& grid) {
    for (const auto& lane : grid.lanes) {
        for (const auto& cell : lane.cells)
            grid.band = std::max(grid.band, cell.height - kLaneCellGap);
        if (lane.out) {
            int stacked = -kLaneCellGap;
            for (const auto& cell : lane.cells)
                stacked += cell.height;
            grid.band = std::max(grid.band, stacked);
        }
        grid.titled = grid.titled || lane.titled;
    }
}

// A grid whose lanes stack nothing (every column holds one cell, nothing under the columns) has no use for the two-knob
// band: it is as high as its tallest cell, so a lone Level knob leaves no empty block under its title.
void shrinkUnstackedBand(LaneGridShape& grid) {
    bool stacked = false;
    int tallest = 0;
    for (const auto& lane : grid.lanes) {
        for (const auto& cell : lane.cells)
            tallest = std::max(tallest, cell.height - kLaneCellGap);
        const auto indices = columnCellsOf(lane);
        stacked = stacked || indices.size() < lane.cells.size();
        for (const auto& column : packLaneColumns(heightsOf(lane, indices), packBandOf(lane, grid.band) + kLaneCellGap))
            stacked = stacked || column.size() > 1;
    }
    if (!stacked && tallest > 0)
        grid.band = tallest;
}

void packLane(LaneShape& lane, int band) {
    const auto indices = columnCellsOf(lane);
    lane.columns = packLaneColumns(heightsOf(lane, indices), packBandOf(lane, band) + kLaneCellGap);
    for (auto& column : lane.columns)
        for (auto& index : column)
            index = indices[(size_t)index];
    lane.underCells.clear();
    for (int i = 0; i < (int)lane.cells.size(); ++i)
        if (lane.cells[(size_t)i].under)
            lane.underCells.push_back(i);
    lane.columnWidths.clear();
    lane.content = 0;
    for (const auto& column : lane.columns) {
        int width = 0;
        for (int index : column)
            width = std::max(width, lane.cells[(size_t)index].width);
        lane.columnWidths.push_back(width);
        lane.content += (lane.columnWidths.size() > 1 ? kLaneColumnGap : 0) + width;
    }
    for (int index : lane.underCells)
        lane.content = std::max(lane.content, lane.cells[(size_t)index].width);
    if (lane.titled)
        lane.content = std::max(lane.content, lane.titleWidth);
}

int columnsWidthOf(const LaneShape& lane) {
    int width = 0;
    for (size_t c = 0; c < lane.columns.size(); ++c)
        width += (c > 0 ? kLaneColumnGap : 0) + lane.columnWidths[c];
    return width;
}

// The top of a column `height` px high in a band: centred, so a short column (a lone knob, a partial Out column as on
// the Mallet) shares its centre line with the full ones and a column that fills the band (the Out lane's three small
// knobs) sits on both edges. A full-band lane stacks from the top instead, so its first knob stays put while cells a
// mode shows join under it. A lane with under cells centres the whole block (`blockTop`, `blockColumns` high) and its
// columns in the columns' part of it.
int columnTop(const LaneShape& lane, int height, int bandTop, int band, int blockTop, int blockColumns) {
    if (!lane.underCells.empty())
        return blockTop + (blockColumns - height) / 2;
    if (lane.fullBand)
        return bandTop;
    return bandTop + std::max(0, (band - height) / 2);
}

// Where each cell of `lane` goes: columns centred in `usable` (a title wider than the columns leaves them centred under
// it), each column's block placed in the band by columnTop, the under cells stacked under the columns and centred on
// them.
void placeLaneCells(const LaneShape& lane, int laneIndex, juce::Rectangle<int> usable, int bandTop, int band,
                    std::vector<LaneCellPlace>& out) {
    out.assign(lane.cells.size(), {});
    const int columnsWidth = columnsWidthOf(lane);
    const int columnsLeft = usable.getX() + (usable.getWidth() - lane.content) / 2 + (lane.content - columnsWidth) / 2;
    const int blockColumns = tallestColumn(lane);
    const int blockTop = bandTop + std::max(0, (band - blockHeight(lane)) / 2);
    const auto place = [&](int i, int column, int row, int x, int y) {
        const auto& cell = lane.cells[(size_t)i];
        auto& spot = out[(size_t)i];
        spot.lane = laneIndex;
        spot.index = i;
        spot.column = column;
        spot.row = row;
        spot.rect = {x, y, cell.width, cell.height - kLaneCellGap};
    };
    int columnX = columnsLeft;
    for (size_t c = 0; c < lane.columns.size(); ++c) {
        const auto& column = lane.columns[c];
        int cellY = columnTop(lane, stackHeight(lane, column), bandTop, band, blockTop, blockColumns);
        int row = 0;
        for (int i : column) {
            place(i, (int)c, row++, columnX + (lane.columnWidths[c] - lane.cells[(size_t)i].width) / 2, cellY);
            cellY += lane.cells[(size_t)i].height;
        }
        columnX += lane.columnWidths[c] + kLaneColumnGap;
    }
    int underY = blockTop + blockColumns + (blockColumns > 0 ? kLaneCellGap : 0);
    int row = 0;
    for (int i : lane.underCells) {
        const int width = lane.cells[(size_t)i].width;
        place(i, (int)lane.columns.size(), row++, columnsLeft + (columnsWidth - width) / 2, underY);
        underY += lane.cells[(size_t)i].height;
    }
}

// What is left of a distance after the clearance a nudged cell keeps; a neighbour may move toward it too, so it gives
// half.
int spare(int distance) { return std::max(0, distance - kLaneNudgeClear); }

void narrowByNeighbours(std::vector<LaneCellPlace>& cells) {
    for (auto& cell : cells)
        for (const auto& other : cells) {
            if (&other == &cell)
                continue;
            const auto& a = cell.rect;
            const auto& b = other.rect;
            const bool sharesRows = a.getY() < b.getBottom() && b.getY() < a.getBottom();
            const bool sharesColumns = a.getX() < b.getRight() && b.getX() < a.getRight();
            if (sharesRows && b.getRight() <= a.getX())
                cell.slack.left = std::min(cell.slack.left, spare(a.getX() - b.getRight()) / 2);
            if (sharesRows && a.getRight() <= b.getX())
                cell.slack.right = std::min(cell.slack.right, spare(b.getX() - a.getRight()) / 2);
            if (sharesColumns && b.getBottom() <= a.getY())
                cell.slack.up = std::min(cell.slack.up, spare(a.getY() - b.getBottom()) / 2);
            if (sharesColumns && a.getBottom() <= b.getY())
                cell.slack.down = std::min(cell.slack.down, spare(b.getY() - a.getBottom()) / 2);
        }
}

// The fixed edges round lane `index`'s cells: the card's edge or the hairline beside it, the lane's title rule (or the
// top of the grid) above and the bottom of the band.
void slackFromFixedEdges(const LaneGridShape& grid, const LaneGridPlace& place, int index, int contentX, int contentW,
                         int y, std::vector<LaneCellPlace>& cells) {
    const bool first = index == 0;
    const bool last = index == (int)grid.lanes.size() - 1;
    const auto& slot = place.slots[(size_t)index];
    const int leftEdge = first ? contentX - kContentMargin : slot.getX();
    const int rightEdge = last ? contentX + contentW + kContentMargin : slot.getRight();
    const int topEdge = grid.lanes[(size_t)index].titled ? y + kLaneTitleHeight + kLaneRuleWidth : y;
    const int bottomEdge = y + place.titleBand + place.band;
    for (auto& cell : cells) {
        cell.slack.left = spare(cell.rect.getX() - leftEdge);
        cell.slack.right = spare(rightEdge - cell.rect.getRight());
        cell.slack.up = spare(cell.rect.getY() - topEdge);
        cell.slack.down = spare(bottomEdge - cell.rect.getBottom());
    }
}

} // namespace

LaneGridShape shapeLaneGrid(std::vector<LaneShape> lanes) {
    LaneGridShape grid;
    grid.lanes = std::move(lanes);
    growBand(grid);
    shrinkUnstackedBand(grid);
    for (auto& lane : grid.lanes)
        packLane(lane, grid.band);
    // The band grows only when a lane's columns and the cells under them do not fit it; the lanes are packed again
    // against the grown band, so a full-band lane stacks into it.
    int needed = grid.band;
    for (const auto& lane : grid.lanes)
        if (!lane.underCells.empty())
            needed = std::max(needed, blockHeight(lane));
    if (needed > grid.band) {
        grid.band = needed;
        for (auto& lane : grid.lanes)
            packLane(lane, grid.band);
    }
    return grid;
}

std::vector<int> laneNeeds(const LaneGridShape& grid) {
    std::vector<int> needs;
    const int count = (int)grid.lanes.size();
    for (int i = 0; i < count; ++i)
        needs.push_back(grid.lanes[(size_t)i].content + (i > 0 ? kLaneClear : 0) + (i < count - 1 ? kLaneClear : 0));
    return needs;
}

int laneGridWidthNeeded(const LaneGridShape& grid) {
    const auto needs = laneNeeds(grid);
    return std::accumulate(needs.begin(), needs.end(), 0) + std::max(0, (int)needs.size() - 1) * kLaneRuleWidth;
}

LaneGridPlace placeLaneGrid(const LaneGridShape& grid, int contentX, int contentW, int y) {
    LaneGridPlace place;
    place.titleBand = grid.titled ? kLaneTitleBand : 0;
    place.band = grid.band;
    const int count = (int)grid.lanes.size();
    const auto widths = shareLaneWidths(laneNeeds(grid), contentW);
    const int height = place.titleBand + place.band;
    place.cells.resize((size_t)count);
    int x = contentX;
    for (int i = 0; i < count; ++i) {
        const int clearLeft = i > 0 ? kLaneClear : 0;
        const int clearRight = i < count - 1 ? kLaneClear : 0;
        place.slots.push_back({x, y, widths[(size_t)i], height});
        place.usable.push_back({x + clearLeft, y, widths[(size_t)i] - clearLeft - clearRight, height});
        placeLaneCells(grid.lanes[(size_t)i], i, place.usable.back(), y + place.titleBand, place.band,
                       place.cells[(size_t)i]);
        slackFromFixedEdges(grid, place, i, contentX, contentW, y, place.cells[(size_t)i]);
        narrowByNeighbours(place.cells[(size_t)i]);
        x += widths[(size_t)i] + kLaneRuleWidth;
    }
    return place;
}

juce::Point<int> clampLaneNudge(const LaneNudgeSlack& slack, juce::Point<int> nudge, int cap) {
    const auto axis = [cap](int value, int back, int forward) {
        return std::clamp(value, -std::min(cap, back), std::min(cap, forward));
    };
    return {axis(nudge.x, slack.left, slack.right), axis(nudge.y, slack.up, slack.down)};
}

} // namespace synth::cardbody
