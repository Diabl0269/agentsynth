// CardBodyLayout.cpp -- laying a card body out: each shown section's items in card order, as cells (one
// item, or one swap group showing whichever member's condition holds), grouped into runs of one kind (a
// combo stack, toggle rows, a knob grid, a full-width view) placed by the shared run layouts; a run of
// tab sections is one tab strip over the selected tab. One function measures (apply = false) and places
// (apply = true), so the measured height and the real positions cannot drift apart; with null widgets
// (a plan never built) it measures statically. The footer row is CardBodyFooter.cpp.
#include "CardBody.h"
#include "CardBodyCells.h"
#include "CardBodyLanes.h"
#include "CardBodyLayoutWalk.h"
#include "CardBodyViews.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardWidgets/CardFader.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/Graph/CardWidgets/CardXYPad.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>
#include <cmath>
#include <limits>

namespace synth {

static_assert(cardbody::kXYPadWidth == synth::ui::CardXYPad::kSize &&
                  cardbody::kXYPadHeight == synth::ui::CardXYPad::kHeight &&
                  cardbody::kXYPadStripsHeight == synth::ui::CardXYPad::kStripsHeight,
              "the pad cell is the pad");

namespace cardcells {

std::vector<Cell> cellsOf(const CardBodyPlan& plan, const std::vector<int>& indices, bool groupSwaps) {
    std::vector<Cell> cells;
    for (size_t i = 0; i < indices.size();) {
        const auto& item = plan.items[(size_t)indices[i]];
        if (item.isLaneSync(plan)) { // a lane's Sync button sits in its host's caption, not in a cell of its own
            ++i;
            continue;
        }
        if (item.inBand) { // it stands between a face's port names
            ++i;
            continue;
        }
        if (item.collapses && !item.shown) { // a rule took its cell away: the controls after it close up
            ++i;
            continue;
        }
        if (!groupSwaps || item.swapGroup < 0) {
            cells.push_back({indices[i], item.kind, -1});
            ++i;
            continue;
        }
        Cell cell{-1, plan.swapGroups[(size_t)item.swapGroup].cellKind, item.swapGroup};
        for (; i < indices.size() && plan.items[(size_t)indices[i]].swapGroup == cell.group; ++i)
            if (cell.item < 0 && plan.items[(size_t)indices[i]].shown)
                cell.item = indices[i];
        cells.push_back(cell);
    }
    return cells;
}

} // namespace cardcells

namespace {

using Kind = CardBodyItem::Kind;
using cardcells::Cell;
using cardcells::cellsOf;

// The kinds one columns grid holds together: restyling a control among them never moves it to another row.
bool isGridKind(Kind kind) {
    return kind == Kind::Knob || kind == Kind::KnobLarge || kind == Kind::FaderV || kind == Kind::FaderVLong;
}

// The end of the run of cells starting at `cells[from]`: cells of its kind, or any grid kind after a grid kind
// (views are a run of one each).
size_t runEnd(const std::vector<Cell>& cells, size_t from) {
    if (cells[from].runKind == Kind::View)
        return from + 1;
    const bool grid = isGridKind(cells[from].runKind);
    size_t end = from + 1;
    while (end < cells.size() &&
           (cells[end].runKind == cells[from].runKind || (grid && isGridKind(cells[end].runKind))))
        ++end;
    return end;
}

// A widget's own height under its caption, which a swap cell of a taller kind never stretches.
int naturalHeight(const CardBodyItem& item) {
    switch (item.kind) {
    case Kind::Knob:
        return cardbody::kKnobHeight;
    case Kind::KnobLarge:
        return cardbody::kKnobLargeHeight;
    case Kind::FaderV:
        return cardbody::kFaderVHeight;
    case Kind::FaderVLong:
        return cardbody::kFaderVLongHeight;
    case Kind::FaderH:
        return cardbody::kFaderHHeight;
    case Kind::XYPad:
        return xyPadHeight(item);
    case Kind::Button:
        return cardbody::kButtonHeight;
    case Kind::Choice:
    case Kind::Segmented:
    case Kind::Stepper:
    case Kind::Toggle:
        return cardbody::kRowHeight;
    case Kind::View:
        break;
    }
    return std::numeric_limits<int>::max();
}

// Every member of a swap cell takes the cell the run gave its shown member, at its own height, so a
// swap moves nothing and a hidden member's knob-bound jack still lands in the cell.
void fitSwapCell(const CardBodyPlan& plan, const Cell& cell) {
    const auto& shown = plan.items[(size_t)cell.item];
    if (shown.widget == nullptr)
        return;
    auto area = shown.widget->getBounds();
    if (shown.label != nullptr)
        area = area.withX(shown.label->getX()).withWidth(shown.label->getWidth());
    for (int member : plan.swapGroups[(size_t)cell.group].members) {
        const auto& item = plan.items[(size_t)member];
        if (item.widget == nullptr)
            continue;
        auto bounds = area.withHeight(std::min(area.getHeight(), naturalHeight(item)));
        if (CardBodyItem::isVerticalFader(item.kind))
            bounds = bounds
                         .withSizeKeepingCentre(std::min(bounds.getWidth(), synth::ui::CardFader::kVerticalWidth),
                                                bounds.getHeight())
                         .withY(bounds.getY());
        // A one-row member sits in the middle of a taller cell (a fader's or a hero dial's: the LFO's Sync Rate
        // choice); its caption stays on the cell's top edge like the taller member's.
        const int captionY = bounds.getY();
        const auto cellKind = plan.swapGroups[(size_t)cell.group].cellKind;
        if ((CardBodyItem::isVerticalFader(cellKind) || cellKind == Kind::KnobLarge) &&
            !CardBodyItem::isVerticalFader(item.kind) && item.kind != cellKind && area.getHeight() > bounds.getHeight())
            bounds.setY(area.getY() + (area.getHeight() - bounds.getHeight()) / 2);
        item.widget->setBounds(bounds);
        if (item.label != nullptr)
            item.label->setBounds(bounds.getX(), captionY - cardbody::kLabelHeight, bounds.getWidth(),
                                  cardbody::kCaptionBoxHeight);
    }
}

// A view's height now: a live view that folds parts of itself in and out (the step grid) says so; a plan that is only
// measured, and every other view, uses the factory's final height.
int viewHeightOf(const CardBodyItem& view, const CardViewFactory& factory, juce::AudioProcessor* module) {
    if (const auto* animated = dynamic_cast<const CardAnimatedHeightView*>(view.widget))
        return animated->currentLayoutHeight();
    return module != nullptr ? factory.preferredHeight(*module) : 0;
}

// A grid kind's cell height under its caption, and the width its widget draws (0 = the whole cell).
int gridCellHeight(Kind kind) {
    switch (kind) {
    case Kind::KnobLarge:
        return cardbody::kKnobLargeHeight;
    case Kind::FaderV:
        return cardbody::kFaderVHeight;
    case Kind::FaderVLong:
        return cardbody::kFaderVLongHeight;
    default:
        return cardbody::kKnobHeight;
    }
}

int gridWidgetWidth(Kind kind) {
    return CardBodyItem::isVerticalFader(kind) ? synth::ui::CardFader::kVerticalWidth : 0;
}

int layoutRunKind(Kind kind, const std::vector<cardbody::CaptionedWidget>& captioned,
                  const std::vector<juce::Component*>& plain, int columns, int y, const cardbody::BodyGeometry& g,
                  bool apply) {
    switch (kind) {
    case Kind::Choice:
        return cardbody::layoutChoiceRun(captioned, y, g, apply);
    case Kind::Toggle:
        return cardbody::layoutToggleRun(plain, y, g, apply);
    case Kind::Knob:
    case Kind::KnobLarge:
    case Kind::FaderV:
    case Kind::FaderVLong:
        break; // laid out by layoutMixedGridRun, which sees each cell's own kind
    case Kind::XYPad:
        break; // laid out in layoutRun, where each pad says its own height
    case Kind::Button:
        return cardbody::layoutGridRun(captioned, columns, cardbody::kButtonHeight, cardbody::kButtonWidth, y, g,
                                       apply);
    case Kind::FaderH:
        return cardbody::layoutCaptionedRows(captioned, cardbody::kFaderHHeight, true, y, g, apply);
    case Kind::Segmented:
        return cardbody::layoutCaptionedRows(captioned, cardbody::kRowHeight, true, y, g, apply);
    case Kind::Stepper: {
        const int end = cardbody::layoutCaptionedRows(captioned, cardbody::kRowHeight, false, y, g, apply);
        if (apply)
            for (const auto& row : captioned)
                if (auto* stepper = dynamic_cast<synth::ui::CardStepper*>(row.first))
                    stepper->setSize(std::min(stepper->getWidth(), stepper->getIdealWidth()), stepper->getHeight());
        return end;
    }
    case Kind::View:
        break;
    }
    return y;
}

int layoutRun(const CardBodyPlan& plan, juce::AudioProcessor* module, const std::vector<Cell>& run, int columns, int y,
              const cardbody::BodyGeometry& g, bool apply) {
    const auto kind = run.front().runKind;
    if (kind == Kind::View) {
        const auto& view = plan.items[(size_t)run.front().item];
        const auto* factory = findCardViewFactory(view.view);
        const float shown = view.reveal >= 0.0f ? view.reveal : (view.open ? 1.0f : 0.0f);
        if (factory == nullptr || shown <= 0.0f || (apply && view.widget == nullptr))
            return y;
        // A view fading in or out takes its height in step, so the rows around it slide.
        return cardbody::layoutViewRow(
            view.widget, juce::roundToInt((float)viewHeightOf(view, *factory, module) * shown), y, g, apply);
    }
    std::vector<cardbody::CaptionedWidget> captioned;
    std::vector<juce::Component*> plain;
    for (const auto& cell : run) {
        const auto* item = cell.item >= 0 ? &plan.items[(size_t)cell.item] : nullptr;
        captioned.emplace_back(item != nullptr ? item->widget : nullptr, item != nullptr ? item->label : nullptr);
        plain.push_back(item != nullptr ? item->widget : nullptr);
    }
    if (isGridKind(kind)) {
        std::vector<cardbody::GridCell> grid;
        for (size_t i = 0; i < run.size(); ++i)
            grid.push_back({captioned[i], gridCellHeight(run[i].runKind), gridWidgetWidth(run[i].runKind),
                            cardBodyFeelRoom(plan, run[i].group, run[i].item)});
        y = cardbody::layoutMixedGridRun(grid, columns, y, g, apply);
    } else if (kind == Kind::XYPad) {
        std::vector<cardbody::GridCell> pads;
        for (size_t i = 0; i < run.size(); ++i)
            pads.push_back({captioned[i],
                            run[i].item >= 0 ? xyPadHeight(plan.items[(size_t)run[i].item]) : cardbody::kXYPadHeight,
                            cardbody::kXYPadWidth});
        y = cardbody::layoutMixedGridRun(pads, columns, y, g, apply);
    } else
        y = layoutRunKind(kind, captioned, plain, columns, y, g, apply);
    if (apply)
        for (const auto& cell : run)
            if (cell.group >= 0 && cell.item >= 0)
                fitSwapCell(plan, cell);
    return y;
}

int layoutCells(const CardBodyPlan& plan, juce::AudioProcessor* module, const std::vector<Cell>& cells, int columns,
                int y, const cardbody::BodyGeometry& g, bool apply) {
    for (size_t i = 0; i < cells.size();) {
        const size_t end = runEnd(cells, i);
        const std::vector<Cell> run(cells.begin() + (long)i, cells.begin() + (long)end);
        y = layoutRun(plan, module, run, columns, y, g, apply);
        // A grid run ends on its value boxes: whatever comes next keeps the block gap from them (the Glide Mode title
        // touched the Phase and Rand boxes). The other kinds end with their own spacing.
        if (end < cells.size() && isGridKind(run.front().runKind))
            y += cardbody::kBlockGap;
        i = end;
    }
    return y;
}

// A freeform section's cell: its size, and the free position of its item (a swap group's first member
// that has one), nullopt = flows after the positioned cells.
struct FreeCell {
    Cell cell;
    juce::Rectangle<int> size; // width and height only
    std::optional<juce::Point<int>> at;
};

// A cell's size by its kind, and by its item where the item decides the height (an XY pad).
juce::Point<int> cellSizeOf(const CardBodyPlan& plan, const Cell& cell, int columns, const cardbody::BodyGeometry& g) {
    if (cell.runKind == Kind::XYPad && cell.item >= 0)
        return cardBodyCellSize(plan.items[(size_t)cell.item], columns, g);
    auto size = cardBodyCellSize(cell.runKind, columns, g);
    size.y += cardBodyFeelRoom(plan, cell.group, cell.item); // the S | T | D picker under a length knob
    return size;
}

// The cell's natural size: a view's by its factory, any other kind's by cardBodyCellSize.
juce::Rectangle<int> naturalCellSize(const CardBodyPlan& plan, juce::AudioProcessor* module, const Cell& cell,
                                     int columns, const cardbody::BodyGeometry& g) {
    if (cell.runKind != Kind::View) {
        const auto size = cellSizeOf(plan, cell, columns, g);
        return {size.x, size.y};
    }
    const auto& view = plan.items[(size_t)cell.item];
    const auto* factory = findCardViewFactory(view.view);
    const float shown = view.reveal >= 0.0f ? view.reveal : (view.open ? 1.0f : 0.0f);
    return {g.contentW, factory != nullptr ? juce::roundToInt((float)viewHeightOf(view, *factory, module) * shown) : 0};
}

std::optional<juce::Point<int>> positionOf(const CardBodyPlan& plan, const Cell& cell, int section) {
    if (cell.group < 0)
        return cell.item >= 0 ? plan.atIn(cell.item, section) : std::nullopt;
    for (int member : plan.swapGroups[(size_t)cell.group].members)
        if (const auto at = plan.atIn(member, section))
            return at;
    return std::nullopt;
}

// One cell placed exactly as its run layout would place a run of one, in a geometry that is the cell's
// own box (not a double-width card, so a combo stays one column; one column, so a knob fills the box
// instead of a third of it).
void placeFreeCell(const CardBodyPlan& plan, juce::AudioProcessor* module, const FreeCell& free,
                   juce::Point<int> topLeft, const cardbody::BodyGeometry& g) {
    auto cellGeometry = g;
    cellGeometry.width = 0;
    cellGeometry.contentX = cellGeometry.narrowX = topLeft.x;
    cellGeometry.contentW = cellGeometry.narrowW = free.size.getWidth();
    layoutRun(plan, module, {free.cell}, 1, topLeft.y, cellGeometry, true);
}

// A freeform section: cells with a position sit at it (relative to the content origin and the section's
// top, kept inside the content width); the rest flow after them, left to right in rows below the lowest
// positioned cell. Measuring and placing share the walk, so the height cannot drift.
int layoutFreeSection(const CardBodyPlan& plan, juce::AudioProcessor* module, const CardBodyPlan::Section& section,
                      int top, const cardbody::BodyGeometry& g, bool apply) {
    std::vector<FreeCell> positioned;
    std::vector<FreeCell> flowing;
    const int sectionIndex = (int)(&section - plan.sections.data());
    for (const auto& cell : cellsOf(plan, section.items, true)) {
        FreeCell free{cell, naturalCellSize(plan, module, cell, section.columns, g),
                      positionOf(plan, cell, sectionIndex)};
        if (free.size.isEmpty())
            continue;
        (free.at ? positioned : flowing).push_back(free);
    }
    int bottom = top;
    const auto place = [&](const FreeCell& free, juce::Point<int> topLeft) {
        if (apply)
            placeFreeCell(plan, module, free, topLeft, g);
        bottom = std::max(bottom, topLeft.y + free.size.getHeight());
    };
    for (const auto& free : positioned) {
        const int maxX = std::max(g.contentX, g.contentX + g.contentW - free.size.getWidth());
        place(free, {juce::jlimit(g.contentX, maxX, g.contentX + free.at->x), std::max(top, top + free.at->y)});
    }
    int x = g.contentX;
    int rowY = bottom;
    int rowBottom = bottom;
    for (const auto& free : flowing) {
        if (x > g.contentX && x + free.size.getWidth() > g.contentX + g.contentW) {
            x = g.contentX;
            rowY = rowBottom;
        }
        place(free, {x, rowY});
        rowBottom = std::max(rowBottom, rowY + free.size.getHeight());
        x += free.size.getWidth();
    }
    return bottom;
}

int layoutSectionCells(const CardBodyPlan& plan, juce::AudioProcessor* module, const CardBodyPlan::Section& section,
                       int y, const cardbody::BodyGeometry& g, bool apply) {
    if (section.freeform)
        return layoutFreeSection(plan, module, section, y, g, apply);
    return layoutCells(plan, module, cellsOf(plan, section.items, true), section.columns, y, g, apply);
}

// A tab group: the strip across the content width, a gap either side of it, then the selected tab's
// section. The group takes
// its tallest tab's height whichever is selected, so a tab switch never resizes the card; the other
// tabs are only measured (their widgets are hidden and keep their bounds).
int layoutTabGroup(const CardBodyPlan& plan, juce::AudioProcessor* module, const CardBodyPlan::TabGroup& group, int y,
                   const cardbody::BodyGeometry& g, bool apply) {
    y += cardbody::kTabStripGap;
    if (apply && group.strip != nullptr)
        group.strip->setBounds(g.contentX, y, g.contentW, cardbody::kRowHeight);
    y += cardbody::kRowHeight + cardbody::kTabStripGap;
    int tallest = 0;
    for (int tab = 0; tab < (int)group.sections.size(); ++tab) {
        const auto& section = plan.sections[(size_t)group.sections[(size_t)tab]];
        if (!section.visible)
            continue;
        const bool selected = tab == group.selected;
        tallest = std::max(tallest, layoutSectionCells(plan, module, section, y, g, apply && selected) - y);
    }
    return y + tallest;
}

// One section: its header row (a titled one), then its cells; `cellTop` and `cellBottom` are written when placing.
int layoutOneSection(const CardBodyPlan& plan, juce::AudioProcessor* module, const CardBodyPlan::Section& section,
                     int y, const cardbody::BodyGeometry& g, bool apply) {
    if (section.hasHeader()) {
        if (apply && section.header != nullptr)
            section.header->setBounds(g.contentX, y, g.contentW, cardbody::kSectionHeaderHeight);
        y += cardbody::kSectionHeaderHeight;
    }
    if (apply)
        section.cellTop = y;
    y = layoutSectionCells(plan, module, section, y, g, apply);
    if (section.isEmptyTitled())
        y += cardbody::kRowHeight; // the empty slot under a title that kept its group
    // The gap before the next title belongs to the group above it, so groups stay flush against each other (the group
    // move trades flush neighbours) and every title has the same room over it.
    if (section.hasHeader() && !section.footer && section.visible)
        y += cardbody::kSectionTrailGap;
    if (apply)
        section.cellBottom = y;
    return y;
}

// An alternative group (the ADSR's Time and Tempo looks): every member is measured from the same y and the
// group takes the tallest, so the card keeps one size whichever look is shown; only the first member that
// holds is placed. A member that is not shown keeps the bounds it had.
int layoutAltGroup(const CardBodyPlan& plan, juce::AudioProcessor* module, const CardBodyPlan::AltGroup& group, int y,
                   const cardbody::BodyGeometry& g, bool apply) {
    int tallest = 0;
    bool placed = false;
    for (int s : group.sections) {
        const auto& section = plan.sections[(size_t)s];
        const bool place = apply && section.visible && !placed;
        placed = placed || place;
        tallest = std::max(tallest, layoutOneSection(plan, module, section, y, g, place) - y);
    }
    return y + tallest;
}

// ---- Row presentation -------------------------------------------------------------------------------------------
// Consecutive `row` sections sit side by side: each is a block (its header row over its cells in one line), blocks
// flow left to right and wrap to a new line only when the card is too narrow. Cell widths are fixed per kind (not
// measured from the font) so the estimate and the real card agree.
constexpr int kRowBlockGap = 14;
constexpr int kRowCellGap = 4;
constexpr int kRowLineGap = 6;

int rowCellWidth(Kind kind) {
    switch (kind) {
    case Kind::Knob:
        return 56;
    case Kind::KnobLarge:
        return 64;
    case Kind::Toggle:
        return 60;
    case Kind::Choice:
        return 96;
    case Kind::Segmented:
        return 124;
    case Kind::Stepper:
        return 104;
    case Kind::FaderH:
        return 124;
    case Kind::FaderV:
    case Kind::FaderVLong:
        return 40;
    case Kind::XYPad:
        return cardbody::kXYPadWidth;
    case Kind::Button:
        return cardbody::kButtonWidth;
    case Kind::View:
        break;
    }
    return 0;
}

int rowCellWidth(const CardBodyPlan& plan, const Cell& cell) {
    if (cell.item >= 0 && plan.items[(size_t)cell.item].keyField)
        return cardbody::kKeyFieldWidth;
    return rowCellWidth(cell.runKind);
}

struct RowBlock {
    int section = -1;
    std::vector<Cell> cells;
    int width = 0;
    int cellHeight = 0;
};

RowBlock rowBlockOf(const CardBodyPlan& plan, int sectionIndex, const cardbody::BodyGeometry& g) {
    RowBlock block;
    block.section = sectionIndex;
    const auto& section = plan.sections[(size_t)sectionIndex];
    for (const auto& cell : cellsOf(plan, section.items, true)) {
        if (cell.runKind == Kind::View)
            continue;
        block.cells.push_back(cell);
        block.width += (block.cells.size() > 1 ? kRowCellGap : 0) + rowCellWidth(plan, cell);
        block.cellHeight = std::max(block.cellHeight, cellSizeOf(plan, cell, 1, g).y);
    }
    return block;
}

// The run of row sections that starts at `first`: the blocks of the ones shown now.
std::vector<RowBlock> rowBlocksFrom(const CardBodyPlan& plan, int first, const cardbody::BodyGeometry& g) {
    std::vector<RowBlock> blocks;
    for (int s = first; s < (int)plan.sections.size() && plan.sections[(size_t)s].row; ++s) {
        if (plan.sections[(size_t)s].flows())
            break;
        const auto& section = plan.sections[(size_t)s];
        if ((section.visible || section.holding) && !section.inBand)
            blocks.push_back(rowBlockOf(plan, s, g));
    }
    return blocks;
}

void placeRowBlock(const CardBodyPlan& plan, juce::AudioProcessor* module, const RowBlock& block, int x, int y,
                   int headerH, int cellBand, bool lineStart, const cardbody::BodyGeometry& g) {
    const auto& section = plan.sections[(size_t)block.section];
    // A 1 px rule centred in the gap before the block, as tall as its controls; none at the start of a line.
    if (section.divider != nullptr)
        section.divider->setBounds(lineStart ? juce::Rectangle<int>()
                                             : juce::Rectangle<int>(x - kRowBlockGap / 2, y + headerH, 1, cellBand));
    if (section.header != nullptr)
        section.header->setBounds(x, y, std::max(block.width, 60), cardbody::kSectionHeaderHeight);
    section.cellTop = y + headerH;
    section.cellBottom = y + headerH + cellBand;
    int cellX = x;
    for (const auto& cell : block.cells) {
        const int w = rowCellWidth(plan, cell);
        const int h = cellSizeOf(plan, cell, 1, g).y;
        // A cell shorter than the line (a pill beside knobs) sits at the line's vertical middle.
        const int cellY = y + headerH + (cellBand - h) / 2;
        if (cell.item >= 0 || cell.group >= 0) {
            FreeCell free{cell, juce::Rectangle<int>(0, 0, w, h), std::nullopt};
            if (cell.item >= 0)
                placeFreeCell(plan, module, free, {cellX, cellY}, g);
        }
        cellX += w + kRowCellGap;
    }
}

// The group of row sections starting at `first`: lines of blocks. Measuring and placing share the walk.
int layoutRowGroup(const CardBodyPlan& plan, juce::AudioProcessor* module, int first, int y,
                   const cardbody::BodyGeometry& g, bool apply) {
    const auto blocks = rowBlocksFrom(plan, first, g);
    size_t i = 0;
    while (i < blocks.size()) {
        size_t end = i;
        int used = 0;
        for (; end < blocks.size(); ++end) {
            const int next = used + (end > i ? kRowBlockGap : 0) + std::max(blocks[end].width, 60);
            if (end > i && next > g.contentW)
                break;
            used = next;
        }
        bool headed = false;
        int band = 0;
        for (size_t b = i; b < end; ++b) {
            headed = headed || plan.sections[(size_t)blocks[b].section].hasHeader();
            band = std::max(band, blocks[b].cellHeight);
        }
        const int headerH = headed ? cardbody::kSectionHeaderHeight : 0;
        if (apply) {
            int x = g.contentX;
            for (size_t b = i; b < end; ++b) {
                placeRowBlock(plan, module, blocks[b], x, y, headerH, band, b == i, g);
                x += std::max(blocks[b].width, 60) + kRowBlockGap;
            }
        }
        y += headerH + band + kRowLineGap;
        i = end;
    }
    return y;
}

} // namespace

juce::Point<int> cardBodyCellSize(const CardBodyItem& item, int columns, const cardbody::BodyGeometry& g) {
    auto size = cardBodyCellSize(item.kind, columns, g);
    if (item.kind == CardBodyItem::Kind::XYPad)
        size.y = cardbody::kLabelHeight + xyPadHeight(item);
    return size;
}

// The widths and heights the run layouts give a cell of its kind.
juce::Point<int> cardBodyCellSize(CardBodyItem::Kind kind, int columns, const cardbody::BodyGeometry& g) {
    using namespace cardbody;
    const int gridW = gridCellWidth(columns, g);
    switch (kind) {
    case Kind::Knob:
        return {gridW, kLabelHeight + kKnobHeight};
    case Kind::KnobLarge:
        return {gridW, kLabelHeight + kKnobLargeHeight};
    case Kind::FaderV:
        return {gridW, kLabelHeight + kFaderVHeight};
    case Kind::FaderVLong:
        return {gridW, kLabelHeight + kFaderVLongHeight};
    case Kind::XYPad:
        return {gridW, kLabelHeight + kXYPadHeight};
    case Kind::Button:
        return {gridW, kLabelHeight + kButtonHeight};
    case Kind::FaderH:
        return {g.contentW, kLabelHeight + kFaderHHeight};
    case Kind::Segmented:
        return {g.contentW, kLabelHeight + kRowHeight};
    case Kind::Stepper:
    case Kind::Choice:
        return {g.narrowW, kLabelHeight + kRowHeight};
    case Kind::Toggle:
        return {g.contentW, kRowHeight};
    case Kind::View:
        break;
    }
    return {};
}

int layoutCardBodyItems(const CardBodyPlan& plan, juce::AudioProcessor* module, const std::vector<int>& indices,
                        int columns, int y, const cardbody::BodyGeometry& g, bool apply) {
    return layoutCells(plan, module, cellsOf(plan, indices, false), columns, y, g, apply);
}

// A titled section starts with its header row across the content width; an untitled one (every
// automatic layout) has none, so those cards keep their exact geometry. A section whose visibleWhen
// does not hold takes no space; the footer is laid out on its own, under the card's chrome. A run of
// tab sections is laid out once, as its tab group, where its first section stands.
int layoutCardBodySections(const CardBodyPlan& plan, juce::AudioProcessor* module, int y,
                           const cardbody::BodyGeometry& g, bool apply) {
    bool placedAbove = false;
    for (int s = 0; s < (int)plan.sections.size(); ++s) {
        const auto& section = plan.sections[(size_t)s];
        if (section.footer)
            continue;
        const int groupTop = y;
        if (section.mode || section.lane) {
            const int top = placedAbove ? y + cardbody::kBlockGap : y;
            const bool starts = s == 0 || !plan.sections[(size_t)s - 1].lane;
            int bottom = top;
            if (section.mode)
                bottom = layoutCardBodyModeRow(plan, module, s, top, g, apply);
            else if (starts)
                bottom = layoutCardBodyLanes(plan, module, s, top, g, apply);
            y = bottom > top ? bottom : y;
            placedAbove = placedAbove || y > groupTop;
            continue;
        }
        if (section.row) {
            const auto* before = s > 0 ? &plan.sections[(size_t)s - 1] : nullptr;
            if (before == nullptr || !before->row || before->flow != section.flow)
                y = section.flows()
                        ? layoutCardBodyFlow(plan, module, s, placedAbove ? y + cardbody::kBlockGap : y, g, apply)
                        : layoutRowGroup(plan, module, s, y, g, apply);
            placedAbove = placedAbove || y > groupTop;
            continue;
        }
        if (section.tabGroup >= 0) {
            const auto& group = plan.tabGroups[(size_t)section.tabGroup];
            if (group.sections.front() == s)
                y = layoutTabGroup(plan, module, group, y, g, apply);
            placedAbove = placedAbove || y > groupTop;
            continue;
        }
        if (section.altGroup >= 0) {
            const auto& group = plan.altGroups[(size_t)section.altGroup];
            if (group.sections.front() == s) {
                const int top = placedAbove ? y + cardbody::kBlockGap : y;
                const int bottom = layoutAltGroup(plan, module, group, top, g, apply);
                y = bottom > top ? bottom : y; // a group with nothing to show takes no gap either
            }
            placedAbove = placedAbove || y > groupTop;
            continue;
        }
        if (section.inBand || (!section.visible && !section.holding)) // a holding one is still on its way out
            continue;
        // An untitled section under another one keeps the block gap from it: its first captions would otherwise
        // sit against the value boxes above, and Edit Layout's outlines (which keep clear room round every caption)
        // would run into the cells above. A titled group stands flush under the one above: the group move trades
        // flush neighbours.
        const int before = y;
        const int top = placedAbove && !section.hasHeader() && section.visible ? y + cardbody::kBlockGap : y;
        const int bottom = layoutOneSection(plan, module, section, top, g, apply);
        y = bottom > top ? bottom : before; // a section with nothing to show takes no gap either
        placedAbove = placedAbove || y > before;
    }
    return y;
}

namespace {

// A caption keeps kCaptionSideInset of border either side so Edit Layout's outline has room beside its words, but a
// cell too narrow for the words with that border gives up border (down to the label's own 5) before the words squeeze.
void fitCaptionInsets(const CardBodyPlan& plan) {
    for (const auto& item : plan.items) {
        auto* label = dynamic_cast<juce::Label*>(item.label);
        if (label == nullptr || item.section < 0 || plan.sections[(size_t)item.section].footer ||
            plan.sections[(size_t)item.section].row || plan.sections[(size_t)item.section].mode)
            continue;
        // The words in the UI face the label is drawn in (the embedded one on every platform), not the system font.
        const float words =
            (float)synth::theme::AppLookAndFeel::uiTextWidth(label->getText(), label->getFont().getHeight());
        // The words may squeeze to the label's least scale before they elide, so that is the width they need.
        const float scale = label->getMinimumHorizontalScale() > 0.0f
                                ? label->getMinimumHorizontalScale()
                                : juce::Font::getDefaultMinimumHorizontalScaleFactor();
        const int spare = (int)std::floor(((float)label->getWidth() - std::ceil(words * scale) - 1.0f) / 2.0f);
        const int side = juce::jlimit(5, cardbody::kCaptionSideInset, spare);
        label->setBorderSize(juce::BorderSize<int>(1, side, 1, side));
    }
}

} // namespace

namespace cardcells {

void placeCellIn(const CardBodyPlan& plan, juce::AudioProcessor* module, const Cell& cell, juce::Rectangle<int> box,
                 const cardbody::BodyGeometry& g) {
    FreeCell free{cell, juce::Rectangle<int>(0, 0, box.getWidth(), box.getHeight()), std::nullopt};
    placeFreeCell(plan, module, free, box.getPosition(), g);
}

} // namespace cardcells

int CardBody::layout(int y, const cardbody::BodyGeometry& g, bool apply) const {
    refreshReveals();
    if (apply) {
        uncoverRidden();
        rideDx_ = 0;
        laidOutWidth_ = g.width;
    }
    const int bottom = layoutCardBodySections(plan_, module_, y, g, apply);
    if (apply)
        fitCaptionInsets(plan_);
    return bottom;
}

int CardBody::layoutItems(const std::vector<int>& indices, int columns, int y, const cardbody::BodyGeometry& g,
                          bool apply) const {
    const int bottom = layoutCardBodyItems(plan_, module_, indices, columns, y, g, apply);
    if (apply)
        fitCaptionInsets(plan_);
    return bottom;
}

} // namespace synth
