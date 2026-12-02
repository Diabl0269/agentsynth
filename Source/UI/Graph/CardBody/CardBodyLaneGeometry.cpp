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
// cells (or its tallest cell) need, so the Out lane's taller band does not make a fader stack under a knob.
int packBandOf(const LaneShape& lane, int band) {
    if (lane.out)
        return band;
    int tallest = kLaneStackBand;
    for (const auto& cell : lane.cells)
        tallest = std::max(tallest, cell.height - kLaneCellGap);
    return std::min(band, tallest);
}

std::vector<int> heightsOf(const LaneShape& lane) {
    std::vector<int> heights;
    for (const auto& cell : lane.cells)
        heights.push_back(cell.height);
    return heights;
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

// A grid whose lanes stack nothing (every column holds one cell) has no use for the two-knob band: it is as high as its
// tallest cell, so a lone Level knob leaves no empty block under its title.
void shrinkUnstackedBand(LaneGridShape& grid) {
    bool stacked = false;
    int tallest = 0;
    for (const auto& lane : grid.lanes) {
        for (const auto& cell : lane.cells)
            tallest = std::max(tallest, cell.height - kLaneCellGap);
        for (const auto& column : packLaneColumns(heightsOf(lane), packBandOf(lane, grid.band) + kLaneCellGap))
            stacked = stacked || column.size() > 1;
    }
    if (!stacked && tallest > 0)
        grid.band = tallest;
}

void packLane(LaneShape& lane, int band) {
    lane.columns = packLaneColumns(heightsOf(lane), packBandOf(lane, band) + kLaneCellGap);
    lane.columnWidths.clear();
    lane.content = 0;
    for (const auto& column : lane.columns) {
        int width = 0;
        for (int index : column)
            width = std::max(width, lane.cells[(size_t)index].width);
        lane.columnWidths.push_back(width);
        lane.content += (lane.columnWidths.size() > 1 ? kLaneColumnGap : 0) + width;
    }
    if (lane.titled)
        lane.content = std::max(lane.content, lane.titleWidth);
}

// Where each cell of `lane` goes: columns centred in `usable` (a title wider than the columns leaves them centred under
// it), each column's block centred in the band.
void placeLaneCells(const LaneShape& lane, int laneIndex, juce::Rectangle<int> usable, int bandTop, int band,
                    std::vector<LaneCellPlace>& out) {
    out.assign(lane.cells.size(), {});
    int columnX = usable.getX() + (usable.getWidth() - lane.content) / 2;
    int columnsWidth = 0;
    for (size_t c = 0; c < lane.columns.size(); ++c)
        columnsWidth += (c > 0 ? kLaneColumnGap : 0) + lane.columnWidths[c];
    columnX += (lane.content - columnsWidth) / 2;
    for (size_t c = 0; c < lane.columns.size(); ++c) {
        const auto& column = lane.columns[c];
        int height = 0;
        for (int i : column)
            height += lane.cells[(size_t)i].height;
        height -= kLaneCellGap; // no gap after a column's last cell
        // Every column's block is centred in the band, so a short column (a lone knob, a partial Out column as on the
        // Mallet) shares its centre line with the full ones; a column that fills the band (the Out lane's three small
        // knobs) sits on both edges.
        int cellY = bandTop + std::max(0, (band - height) / 2);
        int row = 0;
        for (int i : column) {
            const auto& cell = lane.cells[(size_t)i];
            auto& place = out[(size_t)i];
            place.lane = laneIndex;
            place.index = i;
            place.column = (int)c;
            place.row = row++;
            place.rect = {columnX + (lane.columnWidths[c] - cell.width) / 2, cellY, cell.width,
                          cell.height - kLaneCellGap};
            cellY += cell.height;
        }
        columnX += lane.columnWidths[c] + kLaneColumnGap;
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
