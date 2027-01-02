// CardBodyLanes.cpp -- the lane grid and the mode row of a card body. A lane grid is consecutive `lane` sections side
// by side: each lane packs its cells into columns of a band two knob cells high (a column is filled top to bottom while
// the next cell fits, a column's block is centred in the band), lanes are apart by a 1 px hairline with kLaneClear of
// clear space either side, a titled lane has its title as a header over a hairline, and the Out lane (small knobs) is
// always last. Spare width is shared evenly among the lanes; when the lanes need more than the
// card has, the card widens (cardBodyLaneWidthNeeded). Cell widths are fixed per kind, not measured from the font
// (a pill's and a title's width come from the shared text measure), so the static estimate and the live card agree.
// docs/layout/module-card-layout.md#lane-presentation.
#include "CardBodyLanes.h"
#include "CardBodyCells.h"
#include "CardBodyLaneGeometry.h"
#include "CardBodyLaneTitle.h"
#include "CardBodyLaneView.h"
#include "CardBodyLayoutWalk.h"
#include "LaneHairline.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardWidgets/PitchKeyPill.h"
#include "UI/Layout/LayoutUtil.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeelFader.h"
#include <algorithm>
#include <cmath>
#include <numeric>

namespace synth {

namespace cardbody {

namespace {

// Fills columns top to bottom, starting the next column once the next cell no longer fits `capacity`.
std::vector<std::vector<int>> packGreedy(const std::vector<int>& heights, int capacity) {
    std::vector<std::vector<int>> columns;
    int used = 0;
    for (int i = 0; i < (int)heights.size(); ++i) {
        if (columns.empty() || used + heights[(size_t)i] > capacity) {
            columns.emplace_back();
            used = 0;
        }
        columns.back().push_back(i);
        used += heights[(size_t)i];
    }
    return columns;
}

// The least height the same number of columns can all stay within: the tallest column of the best split of the cells,
// in order, into `count` runs (a small search, a lane has a handful of cells).
int leastColumnHeight(const std::vector<int>& heights, int count, int band) {
    int low = *std::max_element(heights.begin(), heights.end());
    for (int capacity = low; capacity < band; ++capacity)
        if ((int)packGreedy(heights, capacity).size() <= count)
            return capacity;
    return band;
}

} // namespace

std::vector<std::vector<int>> packLaneColumns(const std::vector<int>& heights, int band) {
    auto columns = packGreedy(heights, band);
    // A lane of more than one column is balanced: the cells are split so the tallest column is as short as it can be
    // (BPM | Rate over Steps rather than BPM over Rate | Steps), and a tie keeps the first columns fullest.
    if (columns.size() > 1)
        columns = packGreedy(heights, leastColumnHeight(heights, (int)columns.size(), band));
    return columns;
}

std::vector<int> shareLaneWidths(const std::vector<int>& needs, int available) {
    const int count = (int)needs.size();
    if (count == 0)
        return {};
    const int needed = std::accumulate(needs.begin(), needs.end(), 0) + (count - 1) * kLaneRuleWidth;
    const int spare = std::max(0, available - needed);
    std::vector<int> widths;
    for (int i = 0; i < count; ++i)
        widths.push_back(needs[(size_t)i] + spare / count + (i < spare % count ? 1 : 0));
    return widths;
}

int laneCardWidthFor(int lanesWidth, int modeWidth) {
    const int content = std::max(lanesWidth, modeWidth) + 2 * kContentMargin;
    return std::max(synth::LayoutUtil::kSingleWidth, (content + 3) / 4 * 4);
}

} // namespace cardbody

namespace {

using Kind = CardBodyItem::Kind;
using cardcells::Cell;
using Theme = synth::theme::AppLookAndFeel;
using namespace cardbody;

constexpr int kKnobCellWidth = 60;
constexpr int kKnobWidgetInset = 2; // a knob keeps this much of its cell either side, so two columns never touch
constexpr int kHeroCellWidth = 72;
constexpr int kPillHeight = Theme::kTogglePillHeight;

// ---- Cells -----------------------------------------------------------------------------------------------------

constexpr int kSyncButtonHeight = kPillHeight; // the same pill as the footer row's, so it reads the same lit
constexpr int kSyncCaptionPad = 6;             // a caption's own side padding, as the caption box is sized to its words
constexpr int kSyncCaptionGap = 2;             // between the caption and its Sync button
// Edit Layout draws a pill's outline further out than the pill, and a caption's Sync button stands above its cell: a
// pill keeps 2 px more above it (a light theme's focus ring grows 1.5 px), and its slot the extra room under it, so no
// outline in a column crosses another.
constexpr int kPillTopRoom = (kRowHeight - kPillHeight) / 2 + 2;
constexpr int kPillSlotRoom = kPillTopRoom + (kSyncButtonHeight - kCaptionBoxHeight) / 2 + 2;
constexpr float kCaptionFontHeight = 15.0f;
constexpr int kCaptionPad = 6; // a caption keeps this much beside its words (the label's 5 px border and a pixel more)

struct LaneCell {
    Cell cell;
    int width = 0;
    int height = 0;
    bool small = false;
    bool pill = false;
    bool under = false;   // placed under the lane's columns (CardBodyItem::underColumns)
    bool fullInk = false; // its widget is drawn across the cell's whole width
    int sync = -1;        // the Sync button (an item index) at the end of this cell's caption, or -1
    int captionWidth = 0; // that caption's box, sized to its words
    int syncWidth = 0;    // and the button
};

// The members of a cell's items: the swap group's, or the one item.
std::vector<int> cellMembers(const CardBodyPlan& plan, const Cell& cell) {
    if (cell.group >= 0)
        return plan.swapGroups[(size_t)cell.group].members;
    return cell.item >= 0 ? std::vector<int>{cell.item} : std::vector<int>{};
}

// The Sync button at the end of the caption of `cell` in lane `section`: its host is a member of the cell. It takes no
// cell of its own (CardBodyItem::isLaneSync); one that stands on the lane's title belongs to no cell.
int syncButtonOf(const CardBodyPlan& plan, const Cell& cell, int section) {
    const auto members = cellMembers(plan, cell);
    const int onTitle = laneTitleSyncOf(plan, section);
    for (int i = 0; i < (int)plan.items.size(); ++i)
        if (i != onTitle && plan.items[(size_t)i].isLaneSync(plan))
            for (int host : plan.items[(size_t)i].syncHosts)
                if (std::find(members.begin(), members.end(), host) != members.end())
                    return i;
    return -1;
}

int laneCellHeight(Kind kind) {
    switch (kind) {
    case Kind::Knob:
        return kLabelHeight + kKnobHeight;
    case Kind::KnobLarge:
        return kLabelHeight + kKnobLargeHeight;
    case Kind::FaderV:
        return kLabelHeight + kFaderVHeight;
    case Kind::FaderVLong:
        return kLabelHeight + kFaderVLongHeight;
    case Kind::FaderH:
        return kLabelHeight + kFaderHHeight;
    case Kind::XYPad:
        return kLabelHeight + kXYPadHeight;
    case Kind::Button:
        return kLabelHeight + kButtonHeight;
    case Kind::Choice:
    case Kind::Segmented:
    case Kind::Stepper:
        return kLabelHeight + kRowHeight;
    case Kind::Toggle:
        return kRowHeight;
    case Kind::View:
        break;
    }
    return 0;
}

int laneCellWidth(Kind kind) {
    switch (kind) {
    case Kind::Knob:
        return kKnobCellWidth;
    case Kind::KnobLarge:
        return kHeroCellWidth;
    case Kind::Choice:
        return 96;
    case Kind::Segmented:
    case Kind::FaderH:
        return 124;
    case Kind::Stepper:
        return 96; // as wide as a Choice, so a Rate choice and a Steps stepper stacked in one column share both edges
    case Kind::FaderV:
    case Kind::FaderVLong:
        return 42; // 1 px beside the fader's 40: Edit Layout outlines of faders in neighbouring lanes stay apart
    case Kind::XYPad:
        return kXYPadWidth;
    case Kind::Button:
        return kButtonWidth;
    case Kind::Toggle:
    case Kind::View:
        break;
    }
    return 0;
}

// The room a horizontal fader leaves empty left of what it paints: its cap stands off its left end by the painter's
// margin, and the cap's soft shadow reaches kCapShadowReach past it. The value box at the right end has no such room.
constexpr int kCapShadowReach = 3;

int horizontalFaderInkOffset(const juce::Component& fader) {
    const auto metrics = synth::theme::fader::metricsFor(false, fader.getWidth(), fader.getHeight());
    return synth::theme::fader::thumbRadiusFor(false, fader.getWidth(), fader.getHeight()) -
           (int)std::floor(metrics.capW * 0.5f) + kCapShadowReach;
}

// The width of a caption's words as its label draws them: the Label default height (15 px) in the UI face the look and
// feel resolves for it, the embedded one on every platform, measured without a component so the card-size estimate
// and the live card agree.
int captionWordsWidth(const CardBodyItem& item) { return Theme::uiTextWidth(item.captionText(), kCaptionFontHeight); }

// True when every member of `cell` is a small knob: a single one, or a swap group of them (Morph X, shown only in
// Custom, in the Filter's small-knob Motion lane).
bool cellIsSmall(const CardBodyPlan& plan, const Cell& cell) {
    const auto members = cellMembers(plan, cell);
    return !members.empty() && std::all_of(members.begin(), members.end(),
                                           [&plan](int member) { return plan.items[(size_t)member].small; });
}

bool cellIsUnder(const CardBodyPlan& plan, const Cell& cell) {
    const auto members = cellMembers(plan, cell);
    return !members.empty() && std::all_of(members.begin(), members.end(),
                                           [&plan](int member) { return plan.items[(size_t)member].underColumns; });
}

// A Song key switch standing in a cell keeps room for its arrow, so turning it on moves nothing.
int pillWidthOf(const CardBodyItem& item) {
    return item.pitchKey ? synth::ui::PitchKeyPill::kWidth : Theme::togglePillWidth(item.captionText());
}

// `section`: the lane whose cell it is, -1 for none. `asSmall`: the cell is to stand in a lane whose knobs are drawn
// small (the Out lane, a small-knob lane).
LaneCell laneCellOf(const CardBodyPlan& plan, const Cell& cell, int section, bool asSmall = false,
                    bool notSmall = false) {
    LaneCell out;
    out.cell = cell;
    const auto* item = cell.item >= 0 ? &plan.items[(size_t)cell.item] : nullptr;
    out.pill = item != nullptr && item->pill && cell.group < 0;
    out.small = !notSmall && (asSmall || cellIsSmall(plan, cell));
    out.under = cellIsUnder(plan, cell);
    out.height = item != nullptr && cell.runKind == Kind::XYPad ? kLabelHeight + xyPadHeight(*item)
                                                                : laneCellHeight(cell.runKind);
    out.width = laneCellWidth(cell.runKind);
    if (out.small) {
        out.width = kSmallKnobCellWidth;
        out.height = kSmallKnobCellHeight;
    } else if (out.pill) {
        out.width = pillWidthOf(*item);
        out.height += kPillSlotRoom;
    } else if (item != nullptr && item->keyField) {
        out.width = kKeyFieldWidth;
    }
    // Every caption is drawn at its full width: a cell is at least as wide as its widest member's words, so a long
    // caption (Input Gain over a knob, Threshold over a fader) widens its cell instead of squeezing its glyphs.
    if (!out.pill)
        for (int member : cellMembers(plan, cell))
            out.width = std::max(out.width, captionWordsWidth(plan.items[(size_t)member]) + 2 * kCaptionPad);
    if (!out.small && !out.pill) {
        out.sync = syncButtonOf(plan, cell, section);
        if (out.sync >= 0) {
            for (int member : cellMembers(plan, cell))
                out.captionWidth =
                    std::max(out.captionWidth, captionWordsWidth(plan.items[(size_t)member]) + 2 * kSyncCaptionPad);
            out.syncWidth = laneSyncWidth(plan.items[(size_t)out.sync]);
            out.width = std::max(out.width, out.captionWidth + kSyncCaptionGap + out.syncWidth);
        }
    }
    out.fullInk = !out.small && !out.pill &&
                  (cell.runKind == Kind::Choice || cell.runKind == Kind::Stepper || cell.runKind == Kind::Segmented ||
                   cell.runKind == Kind::FaderH);
    out.height += cardBodyFeelRoom(plan, cell.group, cell.item); // the S | T | D picker under a length knob
    out.height += kLaneCellGap; // a cell's slot in its column includes the gap to the next one
    return out;
}

// ---- Lanes -----------------------------------------------------------------------------------------------------

struct Lane {
    int section = -1;
    bool out = false;
    bool smallKnobs = false;
    std::vector<LaneCell> cells;
    bool titled = false;
    int titleWidth = 0;
    int titleSync = -1; // the Sync button on the title (an item index), or -1
    int titleSyncWidth = 0;
    int titleKey = -1; // the Song key switch on the title (an item index), or -1
};

juce::String titleText(const CardBodyPlan::Section& section) { return section.title->trim(); }

// A title's width as the header draws it: bold, with a little letter spacing. No padding on top: the header label
// has no border, so a title as wide as its lane's controls fits without widening the lane.
int titleWidthOf(const juce::String& text) {
    return Theme::uiTextWidth(text, kLaneTitleFontHeight) +
           juce::roundToInt(kLaneTitleKerning * kLaneTitleFontHeight * (float)text.length());
}

// The lane grid that starts at section `first`: its lanes in layout order but for the Out lane, which goes last, and
// the shape they pack into (the band they share and each lane's columns).
struct LaneGrid {
    std::vector<Lane> lanes;
    LaneGridShape shape;
};

// Packs the lanes' cells into `grid.shape`; called again after a hypothetical change of cells.
void shapeGrid(LaneGrid& grid) {
    std::vector<LaneShape> shapes;
    for (const auto& lane : grid.lanes) {
        LaneShape shape;
        shape.out = lane.out;
        shape.fullBand = lane.smallKnobs;
        shape.titled = lane.titled;
        shape.titleWidth = lane.titleWidth;
        shape.titleButton = lane.titleSync >= 0;
        shape.titleKey = lane.titleKey >= 0;
        for (const auto& cell : lane.cells)
            shape.cells.push_back({cell.width, cell.height, cell.small, cell.pill, cell.under, cell.fullInk});
        shapes.push_back(std::move(shape));
    }
    grid.shape = shapeLaneGrid(std::move(shapes));
}

// True when every control of `cell` is a `show` control whose condition does not hold now (a swap group with one
// member is such a cell; a group of alternatives always has one showing).
bool cellIsHiddenByCondition(const CardBodyPlan& plan, const Cell& cell) {
    std::vector<int> members;
    if (cell.group >= 0)
        members = plan.swapGroups[(size_t)cell.group].members;
    else if (cell.item >= 0)
        members = {cell.item};
    if (members.empty())
        return false;
    for (int member : members) {
        const auto& item = plan.items[(size_t)member];
        if (item.shown || !item.when.has_value() || item.when->effect != CardConditionEffect::Show)
            return false;
    }
    return true;
}

// The cells section `s` packs: views, empty cells and controls a condition hides take no room.
std::vector<Cell> packedCellsOf(const CardBodyPlan& plan, int s) {
    std::vector<Cell> packed;
    for (const auto& cell : cardcells::cellsOf(plan, plan.sections[(size_t)s].items, true)) {
        if (cell.runKind == Kind::View || (cell.item < 0 && cell.group < 0))
            continue;
        // A control a condition shows only in some modes (the Filter's Shift and Depth) takes no room until then.
        if (!cellIsHiddenByCondition(plan, cell))
            packed.push_back(cell);
    }
    return packed;
}

LaneGrid laneGridFrom(const CardBodyPlan& plan, int first) {
    LaneGrid grid;
    for (int s = first; s < (int)plan.sections.size() && plan.sections[(size_t)s].lane; ++s) {
        const auto& section = plan.sections[(size_t)s];
        // A lane a condition hides (the LFO's Morph lane outside Custom) takes no room; one fading out still does.
        if (!section.visible && !section.holding)
            continue;
        Lane lane;
        lane.section = s;
        lane.out = section.outLane;
        lane.smallKnobs = section.smallKnobs;
        for (const auto& cell : packedCellsOf(plan, s))
            lane.cells.push_back(laneCellOf(plan, cell, s));
        lane.titled = section.hasHeader();
        if (lane.titled)
            lane.titleWidth = titleWidthOf(titleText(section));
        lane.titleSync = laneTitleSyncOf(plan, s);
        if (lane.titleSync >= 0) {
            lane.titleSyncWidth = laneSyncWidth(plan.items[(size_t)lane.titleSync]);
            lane.titleWidth = laneTitleWidthWithSync(lane.titleWidth, lane.titleSyncWidth);
        }
        lane.titleKey = section.titlePitchKey;
        if (lane.titleKey >= 0)
            lane.titleWidth = laneTitleWidthWithKey(lane.titleWidth, titleText(section).length());
        grid.lanes.push_back(std::move(lane));
    }
    std::stable_partition(grid.lanes.begin(), grid.lanes.end(), [](const Lane& lane) { return !lane.out; });
    shapeGrid(grid);
    return grid;
}

int firstLaneSection(const CardBodyPlan& plan) {
    for (int s = 0; s < (int)plan.sections.size(); ++s)
        if (plan.sections[(size_t)s].lane)
            return s;
    return -1;
}

// A cell's caption and its Sync button as one unit across the top of the cell: the caption (sized to its words) and the
// button right after it, centred together. Every member of a swap group is captioned the same, so each takes the box.
void placeCaptionSync(const CardBodyPlan& plan, const LaneCell& cell, int x, int y) {
    const int total = cell.captionWidth + kSyncCaptionGap + cell.syncWidth;
    const int start = x + (cell.width - total) / 2;
    for (int member : cellMembers(plan, cell.cell))
        if (auto* label = dynamic_cast<juce::Label*>(plan.items[(size_t)member].label)) {
            label->setJustificationType(juce::Justification::centred);
            label->setBounds(start, y, cell.captionWidth, kCaptionBoxHeight);
        }
    if (auto* button = plan.items[(size_t)cell.sync].widget)
        button->setBounds(start + cell.captionWidth + kSyncCaptionGap, y + (kCaptionBoxHeight - kSyncButtonHeight) / 2,
                          cell.syncWidth, kSyncButtonHeight);
}

void placeLaneCellBody(const CardBodyPlan& plan, juce::AudioProcessor* module, const LaneCell& cell, int x, int y,
                       const cardbody::BodyGeometry& g) {
    const auto* item = cell.cell.item >= 0 ? &plan.items[(size_t)cell.cell.item] : nullptr;
    if (item == nullptr)
        return;
    if (cell.small) {
        if (item->label != nullptr)
            item->label->setBounds(x, y, cell.width, kSmallKnobCaptionHeight);
        if (item->widget != nullptr)
            item->widget->setBounds(x, y + kSmallKnobCaptionHeight + kSmallKnobCaptionGap, cell.width,
                                    kSmallKnobWidgetHeight);
    } else if (cell.pill) {
        if (item->widget != nullptr)
            item->widget->setBounds(x, y + kPillTopRoom, cell.width, kPillHeight);
    } else if (cell.cell.runKind == Kind::Knob && cell.cell.group < 0) {
        if (item->label != nullptr)
            item->label->setBounds(x, y, cell.width, kCaptionBoxHeight);
        if (item->widget != nullptr)
            item->widget->setBounds(x + kKnobWidgetInset, y + kLabelHeight, cell.width - 2 * kKnobWidgetInset,
                                    kKnobHeight);
    } else {
        cardcells::placeCellIn(plan, module, cell.cell, {x, y, cell.width, cell.height}, g);
        // A stepper fills its lane cell, so it is as wide as the Choice it stacks with (Rate over Steps).
        if (cell.cell.runKind == Kind::Stepper && cell.cell.group < 0 && item->widget != nullptr)
            item->widget->setSize(cell.width, item->widget->getHeight());
        // A horizontal fader's cap stands off its left end by a margin that its value box (flush right) has no match
        // for, so its ink sits right of the cell's centre: half that margin back puts the ink on the centre.
        if (cell.cell.runKind == Kind::FaderH && cell.cell.group < 0 && item->widget != nullptr)
            item->widget->setTopLeftPosition(item->widget->getX() - horizontalFaderInkOffset(*item->widget) / 2,
                                             item->widget->getY());
    }
}

void placeLaneCell(const CardBodyPlan& plan, juce::AudioProcessor* module, const LaneCell& cell, int x, int y,
                   const cardbody::BodyGeometry& g) {
    placeLaneCellBody(plan, module, cell, x, y, g);
    for (int member : cellMembers(plan, cell.cell)) // the cell is as wide as the words, so they are never squeezed
        if (auto* label = dynamic_cast<juce::Label*>(plan.items[(size_t)member].label))
            label->setMinimumHorizontalScale(1.0f);
    if (cell.sync >= 0)
        placeCaptionSync(plan, cell, x, y);
}

void recordSpot(const CardBodyPlan& plan, const LaneCell& cell, int lane, int column, int row, int gridX, int gridY) {
    const auto spot = CardBodyItem::LaneSpot{
        lane, column, row, gridY, gridX, cardBodyFeelRoom(plan, cell.cell.group, cell.cell.item) > 0};
    if (cell.sync >= 0) // the Sync button is a stop of its host's cell
        plan.items[(size_t)cell.sync].laneSpot = spot;
    if (cell.cell.group < 0) {
        if (cell.cell.item >= 0)
            plan.items[(size_t)cell.cell.item].laneSpot = spot;
        return;
    }
    for (int member : plan.swapGroups[(size_t)cell.cell.group].members)
        plan.items[(size_t)member].laneSpot = spot;
}

// A cell's stored nudge: the first member that has one, in the lane section the cell stands in.
std::optional<juce::Point<int>> nudgeOfCell(const CardBodyPlan& plan, const Cell& cell, int section) {
    for (int member : cellMembers(plan, cell))
        if (const auto nudge = plan.nudgeIn(member, section))
            return nudge;
    return std::nullopt;
}

// The cell's box in its lane: packed, then moved by its stored nudge.
juce::Rectangle<int> nudgedRect(const CardBodyPlan& plan, const LaneCell& cell, const LaneCellPlace& place,
                                int section) {
    const auto nudge = nudgeOfCell(plan, cell.cell, section);
    return nudge ? place.rect.translated(nudge->x, nudge->y) : place.rect;
}

// A freely placed cell may lie over a neighbour or a lane title: its parts are drawn above them. A reset offset is a
// layout write, which rebuilds the card in declaration order.
void raiseCell(const CardBodyPlan& plan, const LaneCell& cell) {
    auto members = cellMembers(plan, cell.cell);
    if (cell.sync >= 0)
        members.push_back(cell.sync);
    for (int member : members)
        for (auto* part : {plan.items[(size_t)member].widget, plan.items[(size_t)member].label})
            if (part != nullptr)
                part->toFront(false);
}

void placeLane(const CardBodyPlan& plan, juce::AudioProcessor* module, const Lane& lane, int index,
               const LaneGridPlace& place, const cardbody::BodyGeometry& g) {
    const auto& section = plan.sections[(size_t)lane.section];
    const auto slot = place.slots[(size_t)index];
    const int y = slot.getY();
    const auto chrome = laneChromeRectsOf(place, index, lane.titled, lane.titleSyncWidth, lane.titleKey >= 0);
    if (section.divider != nullptr)
        section.divider->setBounds(chrome.divider);
    if (section.header != nullptr)
        section.header->setBounds(chrome.header);
    if (section.titleRule != nullptr)
        section.titleRule->setBounds(chrome.titleRule);
    section.cellTop = y + place.titleBand;
    section.cellBottom = section.cellTop + place.band;
    if (const int onTitle = std::max(lane.titleSync, lane.titleKey); onTitle >= 0) {
        const auto& button = plan.items[(size_t)onTitle];
        if (button.widget != nullptr)
            button.widget->setBounds(lane.titleKey >= 0 ? chrome.titleKey : chrome.titleSync);
        // Above every cell of the lane: Tab reads it just before the first one.
        button.laneSpot = CardBodyItem::LaneSpot{index, 0, -1, section.cellTop, g.contentX, false};
    }
    for (size_t c = 0; c < lane.cells.size(); ++c) {
        const auto& cell = lane.cells[c];
        const auto& cellPlace = place.cells[(size_t)index][c];
        recordSpot(plan, cell, index, cellPlace.column, cellPlace.row, g.contentX, section.cellTop);
        // A freely placed cell stays on the card however the card has since changed size.
        const auto moved = nudgedRect(plan, cell, cellPlace, lane.section).getPosition() - cellPlace.rect.getPosition();
        const auto rect = cellPlace.rect + cardbody::clampFreeNudge(cellPlace.rect, g.freeArea, moved);
        placeLaneCell(plan, module, cell, rect.getX(), rect.getY(), g);
        if (rect != cellPlace.rect)
            raiseCell(plan, cell);
    }
}

// ---- The mode row ----------------------------------------------------------------------------------------------

// A caption drawn inline before its control, in the pill's text size (as the footer does).
int inlineCaptionWidth(const juce::String& text) {
    constexpr int kGap = 6;
    return Theme::uiTextWidth(text, Theme::kTogglePillFontHeight) + kGap + (kCaptionSideInset - 5);
}

// One entry at the mode row's right end: a control, or a swap group of pills sharing one cell (`members`, each as wide
// as its own text, the cell as wide as the widest).
struct ModeItem {
    int item = -1;
    std::vector<int> members;
    int width = 0;
    int captionWidth = 0; // an inline caption (a choice at the right end); 0 for a pill
    bool pill = false;
    int span = 1;          // the widest member's span
    int spanningWidth = 0; // that member's own width
};

struct ModeRow {
    int selector = -1; // the first control, on the left
    int selectorMin = 0;
    std::vector<ModeItem> right;
    int rightWidth = 0;
};

// A pill group's cell is as wide as its widest member; a spanning member's width is checked against every cell it
// covers instead (widenForSpans).
void measureModeGroup(ModeItem& entry, const CardBodyPlan& plan) {
    for (int member : entry.members) {
        const auto& item = plan.items[(size_t)member];
        const int width = pillWidthOf(item);
        if (item.span > 1) {
            entry.span = std::max(entry.span, item.span);
            entry.spanningWidth = std::max(entry.spanningWidth, width);
        } else {
            entry.width = std::max(entry.width, width);
        }
    }
}

void addEmptyModeCell(ModeRow& row, const CardBodyPlan& plan, int group) {
    ModeItem entry;
    entry.pill = true;
    entry.members = plan.swapGroups[(size_t)group].members;
    measureModeGroup(entry, plan);
    row.right.push_back(entry);
}

// Adds up the row, first giving a spanning cell whatever its member needs beyond the cells it covers.
void widenForSpans(ModeRow& row) {
    for (size_t i = 0; i < row.right.size(); ++i) {
        auto& entry = row.right[i];
        if (entry.span <= 1)
            continue;
        int room = entry.width;
        for (size_t j = i + 1; j < row.right.size() && j < i + (size_t)entry.span; ++j)
            room += kFooterGap + row.right[j].width;
        entry.width += std::max(0, entry.spanningWidth - room);
    }
    for (size_t i = 0; i < row.right.size(); ++i)
        row.rightWidth += (i == 0 ? 0 : kFooterGap) + row.right[i].width;
}

ModeRow modeRowOf(const CardBodyPlan& plan, int sectionIndex) {
    ModeRow row;
    const auto cells = cardcells::cellsOf(plan, plan.sections[(size_t)sectionIndex].items, true);
    int covered = 0; // cells the last spanning group still runs over, held even while nothing in them shows
    for (const auto& cell : cells) {
        if (cell.runKind == Kind::View)
            continue;
        const bool held = covered > 0;
        covered = std::max(0, covered - 1);
        if (cell.group >= 0)
            covered = std::max(covered, plan.swapGroups[(size_t)cell.group].span - 1);
        if (cell.item < 0) {
            if (held && cell.group >= 0)
                addEmptyModeCell(row, plan, cell.group);
            continue;
        }
        const auto& item = plan.items[(size_t)cell.item];
        if (plan.isModeSelector(cell.item)) {
            row.selector = cell.item;
            const auto labels = item.param != nullptr ? cardBodySegmentLabels(*item.param) : juce::StringArray();
            // A segment squeezes its name to 70% before it ellipsises, so each one is as wide as its longest name
            // needs.
            int segmentWidth = kModeSegmentWidth;
            for (const auto& label : labels)
                segmentWidth = std::max(segmentWidth, (int)std::ceil(Theme::uiTextWidth(label, 15.0f) * 0.7f) + 12);
            row.selectorMin = item.kind == Kind::Segmented ? std::max(2, labels.size()) * segmentWidth : 96;
            continue;
        }
        ModeItem entry;
        entry.item = cell.item;
        entry.pill = item.pill;
        if (cell.group >= 0) {
            entry.members = plan.swapGroups[(size_t)cell.group].members;
            measureModeGroup(entry, plan);
        } else if (item.pill) {
            entry.members = {cell.item};
            entry.width = pillWidthOf(item);
        } else {
            entry.members = {cell.item};
            entry.captionWidth = inlineCaptionWidth(item.captionText());
            entry.width = entry.captionWidth + kModeInlineControlWidth;
        }
        row.right.push_back(entry);
    }
    widenForSpans(row);
    return row;
}

int modeRowWidthNeeded(const ModeRow& row) {
    if (row.selector < 0)
        return row.rightWidth;
    return row.selectorMin + (row.right.empty() ? 0 : kFooterGap + row.rightWidth);
}

} // namespace

namespace {

int modeWidthNeeded(const CardBodyPlan& plan) {
    int mode = 0;
    for (int s = 0; s < (int)plan.sections.size(); ++s)
        if (plan.sections[(size_t)s].mode)
            mode = std::max(mode, modeRowWidthNeeded(modeRowOf(plan, s)));
    return mode;
}

} // namespace

int cardBodyLaneWidthNeeded(const CardBodyPlan& plan) {
    const int first = firstLaneSection(plan);
    if (first < 0)
        return 0;
    return laneCardWidthFor(laneGridWidthNeeded(laneGridFrom(plan, first).shape), modeWidthNeeded(plan));
}

int layoutCardBodyLanes(const CardBodyPlan& plan, juce::AudioProcessor* module, int first, int y,
                        const cardbody::BodyGeometry& g, bool apply) {
    const auto grid = laneGridFrom(plan, first);
    if (grid.lanes.empty())
        return y;
    if (apply) {
        for (int s = first; s < (int)plan.sections.size() && plan.sections[(size_t)s].lane; ++s) {
            const auto& hidden = plan.sections[(size_t)s];
            if (hidden.visible || hidden.holding)
                continue;
            for (auto* part : {hidden.divider, hidden.header, hidden.titleRule}) // no stale place for a hidden lane
                if (part != nullptr)
                    part->setBounds({});
        }
        const auto place = placeLaneGrid(grid.shape, g.contentX, g.contentW, y);
        for (int i = 0; i < (int)grid.lanes.size(); ++i)
            placeLane(plan, module, grid.lanes[(size_t)i], i, place, g);
        if (grid.shape.lone)
            for (const auto& cell : grid.lanes.front().cells)
                for (int member : cellMembers(plan, cell.cell))
                    if (auto* label = dynamic_cast<juce::Label*>(plan.items[(size_t)member].label))
                        label->setJustificationType(juce::Justification::centred);
    }
    return y + grid.shape.titleBand() + grid.shape.band;
}

int layoutCardBodyModeRow(const CardBodyPlan& plan, juce::AudioProcessor*, int section, int y,
                          const cardbody::BodyGeometry& g, bool apply) {
    const auto row = modeRowOf(plan, section);
    const bool selector = row.selector >= 0;
    const int widgetY = y + (selector ? kLabelHeight : 0);
    if (apply) {
        plan.modeRowTop = y;
        plan.modeRowBottom = widgetY + kRowHeight;
        int right = g.contentX + g.contentW;
        for (auto it = row.right.rbegin(); it != row.right.rend(); ++it) {
            const int x = right - it->width;
            for (int member : it->members) {
                const auto& item = plan.items[(size_t)member];
                if (it->pill) {
                    if (item.widget != nullptr)
                        item.widget->setBounds(x, widgetY + (kRowHeight - kPillHeight) / 2, pillWidthOf(item),
                                               kPillHeight);
                } else {
                    if (item.label != nullptr)
                        item.label->setBounds(x, widgetY, it->captionWidth, kRowHeight);
                    if (item.widget != nullptr)
                        item.widget->setBounds(x + it->captionWidth, widgetY, kModeInlineControlWidth, kRowHeight);
                }
            }
            right = x - kFooterGap;
        }
        if (selector) {
            const auto& item = plan.items[(size_t)row.selector];
            const int x = g.contentX + g.modeSelectorLead;
            const int width = g.contentW - g.modeSelectorLead - (row.right.empty() ? 0 : row.rightWidth + kFooterGap);
            if (item.label != nullptr)
                item.label->setBounds(x, y, width, kCaptionBoxHeight);
            if (item.widget != nullptr)
                item.widget->setBounds(x, widgetY, width, kRowHeight);
        }
    }
    return widgetY + kRowHeight;
}

namespace cardbody {

namespace {

// `unnudged`: the parameter whose cell keeps no stored nudge (the one a preview carries).
LaneCellView cellViewOf(const CardBodyPlan& plan, const LaneGrid& grid, const LaneGridPlace& place, int lane, int c,
                        const juce::String& unnudged) {
    const auto& cell = grid.lanes[(size_t)lane].cells[(size_t)c];
    const auto& cellPlace = place.cells[(size_t)lane][(size_t)c];
    LaneCellView view;
    for (int member : cellMembers(plan, cell.cell))
        if (plan.items[(size_t)member].param != nullptr)
            view.paramIds.push_back(plan.items[(size_t)member].param->paramID);
    view.section = grid.lanes[(size_t)lane].section;
    view.lane = lane;
    view.column = cellPlace.column;
    view.row = cellPlace.row;
    view.packed = cellPlace.rect;
    const bool carried = std::find(view.paramIds.begin(), view.paramIds.end(), unnudged) != view.paramIds.end();
    view.rect = carried ? cellPlace.rect : nudgedRect(plan, cell, cellPlace, view.section);
    return view;
}

LaneGridView viewOf(const CardBodyPlan& plan, const LaneGrid& grid, int contentWidth, const juce::String& unnudged = {},
                    int roomLane = -1, int room = 0) {
    LaneGridView view;
    view.cardWidth = contentWidth + 2 * kContentMargin;
    const auto place = placeLaneGrid(grid.shape, kContentMargin, contentWidth, 0, roomLane, room);
    view.titleBand = place.titleBand;
    view.band = place.band;
    view.slots = place.slots;
    for (int i = 0; i < (int)grid.lanes.size(); ++i) {
        view.laneSections.push_back(grid.lanes[(size_t)i].section);
        view.chrome.push_back(laneChromeRectsOf(place, i, grid.lanes[(size_t)i].titled,
                                                grid.lanes[(size_t)i].titleSyncWidth,
                                                grid.lanes[(size_t)i].titleKey >= 0));
    }
    for (int lane = 0; lane < (int)grid.lanes.size(); ++lane)
        for (int c = 0; c < (int)grid.lanes[(size_t)lane].cells.size(); ++c)
            view.cells.push_back(cellViewOf(plan, grid, place, lane, c, unnudged));
    return view;
}

struct CellAt {
    int lane = -1;
    int index = -1;
};

CellAt findCell(const CardBodyPlan& plan, const LaneGrid& grid, const juce::String& paramId) {
    for (int lane = 0; lane < (int)grid.lanes.size(); ++lane)
        for (int c = 0; c < (int)grid.lanes[(size_t)lane].cells.size(); ++c)
            for (int member : cellMembers(plan, grid.lanes[(size_t)lane].cells[(size_t)c].cell))
                if (plan.items[(size_t)member].param != nullptr && plan.items[(size_t)member].param->paramID == paramId)
                    return {lane, c};
    return {};
}

// True when the cell can stand in a lane that draws its knobs small: a single knob with no Sync button.
bool fitsOutLane(const LaneCell& cell) {
    return cell.cell.group < 0 && cell.cell.runKind == Kind::Knob && !cell.pill && cell.sync < 0;
}

// The Out lane and a small-knob lane draw their knobs small: a knob dropped in one is previewed at the size it lands
// at.
bool drawsSmall(const Lane& lane) { return lane.out || lane.smallKnobs; }

} // namespace

std::vector<LanePackedCell> packedLaneCells(const CardBodyPlan& plan, int section) {
    std::vector<LanePackedCell> packed;
    for (const auto& cell : packedCellsOf(plan, section))
        packed.push_back({cellMembers(plan, cell), syncButtonOf(plan, cell, section)});
    return packed;
}

LaneGridView laneGridView(const CardBodyPlan& plan, int contentWidth) {
    const int first = firstLaneSection(plan);
    return first < 0 ? LaneGridView() : viewOf(plan, laneGridFrom(plan, first), contentWidth);
}

LanePreview previewLaneMove(const CardBodyPlan& plan, const juce::String& movedParamId, int targetSection,
                            int visibleSlot, int contentWidth, int hoverRoom,
                            const std::function<int(int)>& fitCardWidth) {
    LanePreview preview;
    const int first = firstLaneSection(plan);
    if (first < 0)
        return preview;
    auto grid = laneGridFrom(plan, first);
    const auto from = findCell(plan, grid, movedParamId);
    int to = -1;
    for (int lane = 0; lane < (int)grid.lanes.size(); ++lane)
        if (grid.lanes[(size_t)lane].section == targetSection)
            to = lane;
    if (from.lane < 0 || to < 0)
        return preview;
    auto cell = grid.lanes[(size_t)from.lane].cells[(size_t)from.index];
    const int fromSection = grid.lanes[(size_t)from.lane].section;
    const bool toSmall = drawsSmall(grid.lanes[(size_t)to]);
    if (from.lane != to && grid.lanes[(size_t)to].out && !fitsOutLane(cell))
        return preview;
    if (from.lane != to && toSmall && fitsOutLane(cell)) {
        cell = laneCellOf(plan, cell.cell, fromSection, true);
    } else if (from.lane != to && drawsSmall(grid.lanes[(size_t)from.lane]) && !toSmall) {
        cell = laneCellOf(plan, cell.cell, fromSection, false,
                          true); // leaving a small lane: drawn at its own kind's size again
    }
    auto& source = grid.lanes[(size_t)from.lane].cells;
    source.erase(source.begin() + from.index);
    auto& target = grid.lanes[(size_t)to].cells;
    const int slot = std::clamp(visibleSlot, 0, (int)target.size());
    target.insert(target.begin() + slot, cell);
    shapeGrid(grid);
    // The card only widens while a cell is carried: the lanes may need more than it has, never less than it keeps.
    const auto fitted = [&fitCardWidth](int width) { return fitCardWidth ? fitCardWidth(width) : width; };
    const int needed = fitted(laneCardWidthFor(laneGridWidthNeeded(grid.shape), modeWidthNeeded(plan)));
    const int current = contentWidth + 2 * kContentMargin;
    preview.widens = needed > current;
    // The hover room is drawn only: what the drop writes (and so whether the card widens) is measured without it.
    const int room = std::max(0, hoverRoom);
    // The room is drawn at the lanes' own pixels, not at a width step, so only the lit lane takes it; the drop then
    // settles the card on its step.
    const int drawn =
        room > 0 ? laneCardWidthFor(laneGridWidthNeeded(grid.shape) + room, modeWidthNeeded(plan)) : needed;
    const bool sameSlot = from.lane == to && from.index == slot;
    preview.view = viewOf(plan, grid, std::max(drawn, current) - 2 * kContentMargin, sameSlot ? "" : movedParamId,
                          room > 0 ? to : -1, room);
    for (const auto& placed : preview.view.cells)
        if (std::find(placed.paramIds.begin(), placed.paramIds.end(), movedParamId) != placed.paramIds.end())
            preview.moved = placed.rect;
    preview.valid = true;
    return preview;
}

} // namespace cardbody

namespace cardcells {

namespace {
constexpr int kNoLane = -1; // a cell standing outside any lane
} // namespace

juce::Point<int> standaloneCellSize(const CardBodyPlan& plan, const Cell& cell) {
    const auto lane = laneCellOf(plan, cell, kNoLane);
    return {lane.width, lane.height};
}

void placeStandaloneCell(const CardBodyPlan& plan, juce::AudioProcessor* module, const Cell& cell,
                         juce::Rectangle<int> box, const cardbody::BodyGeometry& g) {
    auto lane = laneCellOf(plan, cell, kNoLane);
    if (lane.pill) // as wide as its word, in the middle of a wider place
        box = box.withSizeKeepingCentre(std::min(lane.width, box.getWidth()), box.getHeight());
    lane.width = box.getWidth();
    placeLaneCell(plan, module, lane, box.getX(), box.getY(), g);
}

} // namespace cardcells

} // namespace synth
