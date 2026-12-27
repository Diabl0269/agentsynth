// CardBodyFlow.cpp -- row sections that arrange themselves by the card's width (CardSection::flow): side by side as
// columns whose cells wrap, or one section to a line. A macro's suggested face is made of them.
// docs/macros/custom-module-design.md.

#include "UI/Graph/CardBody/CardBodyCells.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLayoutWalk.h"
#include <algorithm>
#include <numeric>

namespace synth {

namespace {

using cardcells::Cell;
using Kind = CardBodyItem::Kind;
using Section = CardBodyPlan::Section;

constexpr int kColumnGap = 16;    // between two columns; the 1 px hairline has 7 px before it and 8 after
constexpr int kMinColumn = 125;   // the least a column is given: decides how many stand side by side
constexpr int kMaxColumns = 3;    // on the widest card too
constexpr int kCellGap = 6;       // between two cells of a line
constexpr int kInkRoom = 5;       // more beside a cell drawn out to its edges, so no two outlines in Edit Layout touch
constexpr int kMaxLine = 200;     // the longest line a column asks room for: three knobs
constexpr int kLeadCellGap = 22;  // between the macro's own knobs, which stand alone across the card
constexpr int kStackedKnob = 82;  // a knob's cell on a card one column wide: a third of it
constexpr int kStackedWide = 200; // a dropdown there, the width such cards give theirs
constexpr int kDividerInset = 4;
constexpr int kSyncRise = 8; // how far a Sync button in a caption, with its outline, stands above the other captions

struct FlowCell {
    Cell cell;
    juce::Point<int> size;
    bool wide = false; // a dropdown or a fader lying down: it stands on a line of its own kind
    int room = 0;      // kept free either side, on top of the gap
};

int gapBetween(const FlowCell& left, const FlowCell& right, int gap) { return gap + left.room + right.room; }

struct FlowLine {
    std::vector<FlowCell> cells;
    int height = 0;
    int width(int gap) const {
        int sum = 0;
        for (size_t i = 0; i < cells.size(); ++i)
            sum += cells[i].size.x + (i > 0 ? gapBetween(cells[i - 1], cells[i], gap) : 0);
        return sum;
    }
};

// A section laid out in a given width.
struct FlowBlock {
    int section = -1;
    std::vector<FlowLine> lines;
    int cellGap = kCellGap;
    bool centred = false;
    int titleRoom = 0; // between the title and a first line that stands higher than its captions
    int height = 0;    // header row included
};

bool isWide(const FlowCell& cell) {
    if (cell.cell.group >= 0)
        return false;
    return cell.cell.runKind == Kind::Choice || cell.cell.runKind == Kind::Segmented ||
           cell.cell.runKind == Kind::Stepper || cell.cell.runKind == Kind::FaderH;
}

bool hasSyncButton(const CardBodyPlan& plan, const FlowCell& cell) {
    const auto& c = cell.cell;
    const auto members = c.group >= 0 ? plan.swapGroups[(size_t)c.group].members : std::vector<int>{c.item};
    return std::any_of(plan.items.begin(), plan.items.end(), [&](const CardBodyItem& item) {
        return item.isLaneSync(plan) && std::any_of(item.syncHosts.begin(), item.syncHosts.end(), [&](int host) {
                   return std::find(members.begin(), members.end(), host) != members.end();
               });
    });
}

// A knob keeps clear of its cell's sides; a box, a pill and a caption with a Sync button beside it reach them.
bool reachesItsSides(const CardBodyPlan& plan, const FlowCell& cell) {
    const auto& c = cell.cell;
    return cell.wide || (c.group < 0 && c.item >= 0 && plan.items[(size_t)c.item].pill) || hasSyncButton(plan, cell);
}

std::vector<FlowCell> flowCellsOf(const CardBodyPlan& plan, const Section& section, bool stacked) {
    std::vector<FlowCell> cells;
    for (const auto& cell : cardcells::cellsOf(plan, section.items, true)) {
        if (cell.runKind == Kind::View)
            continue;
        FlowCell flow{cell, cardcells::standaloneCellSize(plan, cell), false};
        flow.wide = isWide(flow);
        flow.room = reachesItsSides(plan, flow) ? kInkRoom : 0;
        if (stacked)
            flow.size.x = std::max(flow.size.x, flow.wide ? kStackedWide : kStackedKnob);
        cells.push_back(flow);
    }
    return cells;
}

// The cells as lines no wider than `width`; `apart` keeps the wide ones off the knobs' lines.
std::vector<FlowLine> linesOf(const std::vector<FlowCell>& cells, int width, int gap, bool apart) {
    std::vector<FlowLine> lines;
    for (const auto& cell : cells) {
        const bool fits =
            !lines.empty() &&
            lines.back().width(gap) + gapBetween(lines.back().cells.back(), cell, gap) + cell.size.x <= width &&
            !(apart && lines.back().cells.back().wide != cell.wide);
        if (!fits)
            lines.emplace_back();
        lines.back().cells.push_back(cell);
        lines.back().height = std::max(lines.back().height, cell.size.y);
    }
    return lines;
}

FlowBlock blockOf(const CardBodyPlan& plan, int index, int width, bool lead, bool stacked) {
    const auto& section = plan.sections[(size_t)index];
    FlowBlock block;
    block.section = index;
    block.centred = lead || stacked || !section.hasHeader();
    block.cellGap = lead ? kLeadCellGap : kCellGap;
    const auto cells = flowCellsOf(plan, section, stacked && !lead);
    const bool oneLine =
        !stacked && section.flow == CardRowFlow::Lines && linesOf(cells, width, block.cellGap, false).size() <= 1;
    block.lines = linesOf(cells, width, block.cellGap, !oneLine);
    if (section.hasHeader() && !block.lines.empty() &&
        std::any_of(block.lines.front().cells.begin(), block.lines.front().cells.end(),
                    [&](const FlowCell& cell) { return hasSyncButton(plan, cell); }))
        block.titleRoom = kSyncRise;
    block.height = (section.hasHeader() ? cardbody::kSectionHeaderHeight : 0) + block.titleRoom;
    for (size_t i = 0; i < block.lines.size(); ++i)
        block.height += block.lines[i].height + (i > 0 ? cardbody::kBlockGap : 0);
    if (block.lines.empty())
        block.height += cardbody::kRowHeight; // the empty slot under a title that kept its group
    return block;
}

// How wide a column would like to be: up to three of its knobs beside each other.
int wantedWidth(const CardBodyPlan& plan, const Section& section) {
    int wanted = kMinColumn;
    for (const auto& line : linesOf(flowCellsOf(plan, section, false), kMaxLine, kCellGap, true))
        wanted = std::max(wanted, line.width(kCellGap));
    return wanted;
}

// The widths of `count` columns: what the widest section in each wants, then the rest shared; equal shares when the
// card is too narrow for what they want (their cells wrap).
std::vector<int> columnWidths(const CardBodyPlan& plan, const std::vector<int>& sections, int count, int width) {
    const int room = width - kColumnGap * (count - 1);
    std::vector<int> widths((size_t)count, kMinColumn);
    for (size_t i = 0; i < sections.size(); ++i) {
        auto& column = widths[i % (size_t)count];
        column = std::max(column, wantedWidth(plan, plan.sections[(size_t)sections[i]]));
    }
    const int share = room / count;
    if (*std::max_element(widths.begin(), widths.end()) <= share)
        return std::vector<int>((size_t)count, share);
    const int spare = room - std::accumulate(widths.begin(), widths.end(), 0);
    for (auto& column : widths)
        column = spare >= 0 ? column + spare / count : share;
    return widths;
}

void placeBlock(const CardBodyPlan& plan, juce::AudioProcessor* module, const FlowBlock& block,
                juce::Rectangle<int> area, bool divided, const cardbody::BodyGeometry& g) {
    const auto& section = plan.sections[(size_t)block.section];
    if (section.divider != nullptr)
        section.divider->setBounds(divided ? juce::Rectangle<int>(area.getX() - kColumnGap / 2 - 1,
                                                                  area.getY() + kDividerInset, 1,
                                                                  area.getHeight() - 2 * kDividerInset)
                                           : juce::Rectangle<int>());
    int y = area.getY();
    if (section.hasHeader()) {
        if (section.header != nullptr)
            section.header->setBounds(area.getX(), y, area.getWidth(), cardbody::kSectionHeaderHeight);
        y += cardbody::kSectionHeaderHeight;
    }
    section.cellTop = y;
    section.cellBottom = area.getBottom();
    y += block.titleRoom;
    for (const auto& line : block.lines) {
        int x = area.getX() + (block.centred ? (area.getWidth() - line.width(block.cellGap)) / 2 : 0);
        for (size_t i = 0; i < line.cells.size(); ++i) {
            const auto& cell = line.cells[i];
            if (i > 0)
                x += gapBetween(line.cells[i - 1], cell, block.cellGap);
            // A cell shorter than the line (a pill beside knobs) sits at the line's vertical middle.
            const juce::Rectangle<int> box(x, y + (line.height - cell.size.y) / 2, cell.size.x, cell.size.y);
            cardcells::placeStandaloneCell(plan, module, cell.cell, box, g);
            x += cell.size.x;
        }
        y += line.height + cardbody::kBlockGap;
    }
}

// The sections of the run starting at `first` that take room.
std::vector<int> shownInRun(const CardBodyPlan& plan, int first) {
    std::vector<int> shown;
    for (int s = first; s < (int)plan.sections.size(); ++s) {
        const auto& section = plan.sections[(size_t)s];
        if (!section.row || section.flow != plan.sections[(size_t)first].flow)
            break;
        if ((section.visible || section.holding) && section.takesRoom())
            shown.push_back(s);
    }
    return shown;
}

// An untitled section leading the run (the macro's own knobs) stands across the whole card.
bool leadsAcross(const CardBodyPlan& plan, const std::vector<int>& shown) {
    return shown.size() > 1 && !plan.sections[(size_t)shown.front()].hasHeader();
}

} // namespace

int cardBodyFlowColumns(int contentWidth) {
    return juce::jlimit(1, kMaxColumns, (contentWidth + kColumnGap) / (kMinColumn + kColumnGap));
}

int layoutCardBodyFlow(const CardBodyPlan& plan, juce::AudioProcessor* module, int first, int y,
                       const cardbody::BodyGeometry& g, bool apply) {
    const auto flow = plan.sections[(size_t)first].flow;
    auto shown = shownInRun(plan, first);
    const bool stacked = cardBodyFlowColumns(g.contentW) == 1;
    const int top = y;
    const auto lineGap = [&] { return y > top ? cardbody::kBlockGap : 0; };
    if (leadsAcross(plan, shown)) {
        const auto block = blockOf(plan, shown.front(), g.contentW, true, stacked);
        if (apply)
            placeBlock(plan, module, block, {g.contentX, y, g.contentW, block.height}, false, g);
        y += block.height;
        shown.erase(shown.begin());
    }
    if (shown.empty())
        return y;
    const int count = flow == CardRowFlow::Lines ? 1 : std::min((int)shown.size(), cardBodyFlowColumns(g.contentW));
    const auto widths = columnWidths(plan, shown, count, g.contentW);
    for (size_t i = 0; i < shown.size(); i += (size_t)count) {
        std::vector<FlowBlock> blocks;
        int height = 0;
        for (size_t c = 0; c < (size_t)count && i + c < shown.size(); ++c) {
            blocks.push_back(blockOf(plan, shown[i + c], widths[c], false, stacked));
            height = std::max(height, blocks.back().height);
        }
        y += lineGap();
        int x = g.contentX;
        for (size_t c = 0; c < blocks.size(); ++c) {
            if (apply)
                placeBlock(plan, module, blocks[c], {x, y, widths[c], height}, c > 0, g);
            x += widths[c] + kColumnGap;
        }
        y += height;
    }
    return y;
}

juce::Rectangle<int> cardBodyFlowSpare(const CardBodyPlan& plan, int bottom, const cardbody::BodyGeometry& g) {
    int last = (int)plan.sections.size() - 1;
    while (last >= 0 && plan.sections[(size_t)last].footer)
        --last;
    if (last < 0 || !plan.sections[(size_t)last].flows() || plan.sections[(size_t)last].flow == CardRowFlow::Lines)
        return {};
    int first = last;
    while (first > 0 && plan.sections[(size_t)first - 1].row &&
           plan.sections[(size_t)first - 1].flow == plan.sections[(size_t)last].flow)
        --first;
    auto shown = shownInRun(plan, first);
    if (leadsAcross(plan, shown))
        shown.erase(shown.begin());
    if (shown.empty())
        return {};
    const int count = std::min((int)shown.size(), cardBodyFlowColumns(g.contentW));
    const int used = (int)shown.size() % count;
    if (used == 0)
        return {};
    const auto widths = columnWidths(plan, shown, count, g.contentW);
    int x = g.contentX;
    int height = 0;
    for (int c = 0; c < used; ++c) {
        x += widths[(size_t)c] + kColumnGap;
        height = std::max(
            height, blockOf(plan, shown[shown.size() - (size_t)(used - c)], widths[(size_t)c], false, false).height);
    }
    return {x, bottom - height, g.contentX + g.contentW - x, height};
}

} // namespace synth
