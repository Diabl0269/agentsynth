// OnCardLaneMove.cpp -- reordering a lane's controls and storing their nudges in a layout. A plan section maps to a
// layout section as OnCardCells' withCellPositions maps it (the footer, last in the plan, is skipped in the layout). A
// cell is one control, or every member of one swap group, with the Sync button that stands directly before it: they
// move as one block of consecutive layout items, so the plan still binds the button to its host.
#include "OnCardLaneMove.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include <algorithm>

namespace synth::ui {

namespace {

using cardbody::LanePackedCell;

// The layout section the plan's section `planSection` was built from, or -1.
int layoutSectionOf(const CardLayout& layout, const CardBodyPlan& plan, int planSection) {
    int count = 0;
    for (int i = 0; i < (int)layout.sections.size(); ++i) {
        if (layout.sections[(size_t)i].id == CardSection::kFooterId)
            continue;
        if (count++ == planSection)
            return plan.sections[(size_t)planSection].id == layout.sections[(size_t)i].id ? i : -1;
    }
    return -1;
}

// The first layout item of `items` that is the parameter `paramId`, or -1.
int rawIndexOf(const std::vector<CardItem>& items, const juce::String& paramId) {
    for (int i = 0; i < (int)items.size(); ++i)
        if (const auto* param = std::get_if<CardParamItem>(&items[(size_t)i]);
            param != nullptr && param->paramId == paramId)
            return i;
    return -1;
}

juce::String paramIdOf(const CardBodyPlan& plan, int item) {
    return plan.items[(size_t)item].param != nullptr ? plan.items[(size_t)item].param->paramID : juce::String();
}

// The layout items one cell takes: [first, last] in `items`, covering its members and its Sync button, or false when
// one of them is not listed there.
bool blockOf(const CardBodyPlan& plan, const LanePackedCell& cell, const std::vector<CardItem>& items, int& first,
             int& last) {
    first = (int)items.size();
    last = -1;
    std::vector<int> parts = cell.members;
    if (cell.sync >= 0)
        parts.push_back(cell.sync);
    for (int part : parts) {
        const int at = rawIndexOf(items, paramIdOf(plan, part));
        if (at < 0)
            return false;
        first = std::min(first, at);
        last = std::max(last, at);
    }
    return last >= first;
}

struct Located {
    int section = -1;
    int index = -1; ///< The cell's place among the cells the lane packs.
    std::vector<LanePackedCell> cells;
};

bool holdsParam(const CardBodyPlan& plan, const LanePackedCell& cell, const juce::String& paramId) {
    return std::any_of(cell.members.begin(), cell.members.end(),
                       [&](int member) { return paramIdOf(plan, member) == paramId; });
}

// The visible lane that packs a cell holding `paramId`; `only` >= 0 limits the search to that plan section.
Located locate(const CardBodyPlan& plan, const juce::String& paramId, int only) {
    for (int s = 0; s < (int)plan.sections.size(); ++s) {
        const auto& section = plan.sections[(size_t)s];
        if ((only >= 0 && s != only) || !section.lane || !section.visible)
            continue;
        auto cells = cardbody::packedLaneCells(plan, s);
        for (int c = 0; c < (int)cells.size(); ++c)
            if (holdsParam(plan, cells[(size_t)c], paramId))
                return {s, c, std::move(cells)};
    }
    return {};
}

// True when `moved` may stand in the Out lane: one knob, which the lane draws small.
bool fitsOutLane(const CardBodyPlan& plan, const LanePackedCell& moved) {
    if (moved.members.size() != 1 || moved.sync >= 0)
        return false;
    const auto& item = plan.items[(size_t)moved.members.front()];
    return item.kind == CardBodyItem::Kind::Knob && !item.pill && item.swapGroup < 0;
}

// The two lanes are looks of one alternative group (the ADSR's Time and Tempo): a control stands in both, so it cannot
// leave one for another lane without leaving its twin behind.
bool crossesLooks(const CardBodyPlan& plan, int from, int to) {
    return from != to && (plan.sections[(size_t)from].altGroup >= 0 || plan.sections[(size_t)to].altGroup >= 0);
}

bool isTargetLane(const CardBodyPlan& plan, int s) {
    if (s < 0 || s >= (int)plan.sections.size())
        return false;
    const auto& section = plan.sections[(size_t)s];
    return section.lane && section.visible && !section.mode && !section.footer && section.tabGroup < 0;
}

void clearNudges(std::vector<CardItem>& items) {
    for (auto& item : items)
        if (auto* param = std::get_if<CardParamItem>(&item))
            param->nudge = std::nullopt;
}

// Where in `items` the block of the cell at `slot` among `cells` goes: before the cell now there, or after the last
// cell.
std::optional<int> insertionIndex(const CardBodyPlan& plan, const std::vector<LanePackedCell>& cells, int slot,
                                  const std::vector<CardItem>& items) {
    if (cells.empty())
        return (int)items.size();
    int first = 0;
    int last = 0;
    if (!blockOf(plan, cells[(size_t)std::min(slot, (int)cells.size() - 1)], items, first, last))
        return std::nullopt;
    return slot < (int)cells.size() ? first : last + 1;
}

} // namespace

std::optional<CardLayout> moveLaneItem(const CardLayout& layout, const CardBodyPlan& plan, const juce::String& paramId,
                                       int targetPlanSection, int visibleSlot) {
    auto from = locate(plan, paramId, -1);
    if (from.section < 0 || !isTargetLane(plan, targetPlanSection) ||
        crossesLooks(plan, from.section, targetPlanSection))
        return std::nullopt;
    const auto moved = from.cells[(size_t)from.index];
    if (plan.sections[(size_t)targetPlanSection].outLane && targetPlanSection != from.section &&
        !fitsOutLane(plan, moved))
        return std::nullopt;
    auto remaining =
        targetPlanSection == from.section ? from.cells : cardbody::packedLaneCells(plan, targetPlanSection);
    if (targetPlanSection == from.section)
        remaining.erase(remaining.begin() + from.index);
    const int slot = std::clamp(visibleSlot, 0, (int)remaining.size());
    if (targetPlanSection == from.section && slot == from.index)
        return std::nullopt;

    const int fromSection = layoutSectionOf(layout, plan, from.section);
    const int toSection = layoutSectionOf(layout, plan, targetPlanSection);
    if (fromSection < 0 || toSection < 0)
        return std::nullopt;
    auto out = layout;
    auto& source = out.sections[(size_t)fromSection].items;
    int first = 0;
    int last = 0;
    if (!blockOf(plan, moved, source, first, last))
        return std::nullopt;
    std::vector<CardItem> block(source.begin() + first, source.begin() + last + 1);
    source.erase(source.begin() + first, source.begin() + last + 1);
    clearNudges(block);
    auto& target = out.sections[(size_t)toSection].items;
    const auto at = insertionIndex(plan, remaining, slot, target);
    if (!at)
        return std::nullopt;
    target.insert(target.begin() + *at, block.begin(), block.end());
    return out;
}

namespace {

std::optional<CardLayout> writeNudge(const CardLayout& layout, const CardBodyPlan& plan, const juce::String& paramId,
                                     int planSection, std::optional<juce::Point<int>> nudge) {
    const auto at = locate(plan, paramId, planSection);
    const int section = layoutSectionOf(layout, plan, planSection);
    if (at.section < 0 || section < 0)
        return std::nullopt;
    auto out = layout;
    for (int member : at.cells[(size_t)at.index].members)
        if (const int raw = rawIndexOf(out.sections[(size_t)section].items, paramIdOf(plan, member)); raw >= 0)
            std::get<CardParamItem>(out.sections[(size_t)section].items[(size_t)raw]).nudge = nudge;
    if (out == layout)
        return std::nullopt;
    return out;
}

} // namespace

std::optional<CardLayout> nudgeLaneItem(const CardLayout& layout, const CardBodyPlan& plan, const juce::String& paramId,
                                        int planSection, juce::Point<int> nudge) {
    constexpr int limit = CardParamItem::kMaxNudge;
    const juce::Point<int> cut(std::clamp(nudge.x, -limit, limit), std::clamp(nudge.y, -limit, limit));
    return writeNudge(layout, plan, paramId, planSection,
                      cut == juce::Point<int>() ? std::nullopt : std::optional<juce::Point<int>>(cut));
}

std::optional<CardLayout> resetLaneNudge(const CardLayout& layout, const CardBodyPlan& plan,
                                         const juce::String& paramId, int planSection) {
    return writeNudge(layout, plan, paramId, planSection, std::nullopt);
}

} // namespace synth::ui
