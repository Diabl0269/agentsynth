// CardLayoutOnCardEditorLaneDrag.cpp -- dragging a control of a lane card. The control snaps to the lane slot under the
// pointer: the lane is the one under the pointer's x, the slot is counted among that lane's other cells by the
// pointer's column and row. The preview is the lane grid's own (previewLaneMove), so the neighbours glide to where the
// lane packer will put them and the release writes exactly that: ONE layout write, which rebuilds the card (widened
// when the lanes need more room, with the neighbouring cards made room for inside the same undo step by the source's
// write). docs/layout/module-card-layout.md#lane-presentation.
#include "CardLayoutOnCardEditor.h"
#include "OnCardLaneMove.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/PointerState.h"
#include <algorithm>
#include <limits>

namespace synth::ui {

namespace {

// How far x is from `range` (0 inside it).
int distanceToRange(int x, int from, int to) { return x < from ? from - x : x > to ? x - to : 0; }

// The lane whose slot is nearest the pointer's x.
int laneAtX(const cardbody::LaneGridView& view, int x) {
    int best = 0;
    int bestDistance = std::numeric_limits<int>::max();
    for (int i = 0; i < (int)view.slots.size(); ++i) {
        const int d = distanceToRange(x, view.slots[(size_t)i].getX(), view.slots[(size_t)i].getRight());
        if (d < bestDistance) {
            best = i;
            bestDistance = d;
        }
    }
    return best;
}

bool holds(const cardbody::LaneCellView& cell, const juce::String& key) {
    return std::find(cell.paramIds.begin(), cell.paramIds.end(), key) != cell.paramIds.end();
}

// The place among `lane`'s other cells (the one holding `key` not counted) that the point `at` is at: the cell nearest
// across gives the column, then every cell in an earlier column, or above the point in that column, comes before it.
int slotAt(const cardbody::LaneGridView& view, int lane, const juce::String& key, juce::Point<int> at) {
    std::vector<const cardbody::LaneCellView*> others;
    for (const auto& cell : view.cells)
        if (cell.lane == lane && !holds(cell, key))
            others.push_back(&cell);
    if (others.empty())
        return 0;
    const cardbody::LaneCellView* nearest = others.front();
    int bestDistance = std::numeric_limits<int>::max();
    for (const auto* cell : others) {
        const int d = distanceToRange(at.x, cell->packed.getX(), cell->packed.getRight());
        if (d < bestDistance) {
            nearest = cell;
            bestDistance = d;
        }
    }
    return (int)std::count_if(others.begin(), others.end(), [&](const cardbody::LaneCellView* cell) {
        return cell->column < nearest->column || (cell->column == nearest->column && cell->packed.getCentreY() < at.y);
    });
}

// Where the lane grid's own coordinates (across from the card's left edge, down from the top of the grid) sit on the
// card.
juce::Point<int> gridOrigin(const CardBodyPlan& plan, const cardbody::LaneGridView& view, int planSection) {
    return {0, plan.sections[(size_t)planSection].cellTop - view.titleBand};
}

} // namespace

cardbody::LaneGridView CardLayoutOnCardEditor::laneViewNow() const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    return body != nullptr ? cardbody::laneGridView(body->getPlan(), card_->bodyGeometry().contentW)
                           : cardbody::LaneGridView();
}

const cardbody::LaneCellView* CardLayoutOnCardEditor::laneCellFor(const cardbody::LaneGridView& view,
                                                                  const juce::String& key) {
    for (const auto& cell : view.cells)
        if (holds(cell, key))
            return &cell;
    return nullptr;
}

// "Time lane" for a titled lane, "Lane 2" for one with no title.
juce::String CardLayoutOnCardEditor::laneName(int planSection, int lane) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || planSection < 0 || planSection >= (int)body->getPlan().sections.size())
        return {};
    const auto& section = body->getPlan().sections[(size_t)planSection];
    if (section.hasHeader() && section.title.has_value() && section.title->trim().isNotEmpty())
        return section.title->trim() + " lane";
    return "Lane " + juce::String(lane + 1);
}

// The lane's strip of the grid on the card: its slot's width, from the title band down through the band.
juce::Rectangle<int> CardLayoutOnCardEditor::laneAreaOf(int planSection) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return {};
    const auto view = laneViewNow();
    const auto at = std::find(view.laneSections.begin(), view.laneSections.end(), planSection);
    if (at == view.laneSections.end())
        return {};
    const auto slot = view.slots[(size_t)(at - view.laneSections.begin())];
    const auto origin = gridOrigin(body->getPlan(), view, planSection);
    return {slot.getX(), origin.y, slot.getWidth(), view.titleBand + view.band};
}

// A drag of a lane control that begins with Shift held moves it inside its cell instead (LaneNudge.cpp).
bool CardLayoutOnCardEditor::beginLaneDrag() {
    if (!cells_[(size_t)drag_.cell].lane || !currentModifiers().isShiftDown())
        return false;
    const auto view = laneViewNow();
    const auto* cell = laneCellFor(view, cells_[(size_t)drag_.cell].key);
    if (cell == nullptr)
        return false;
    drag_.lane.startNudge = cell->rect.getPosition() - cell->packed.getPosition();
    drag_.lane.nudge = drag_.lane.startNudge;
    return true;
}

// The pointer is over a lane: the control snaps to the slot it would take, the neighbours glide to where the packer
// puts them, and the dashed slot and its chip say so. Where no drop is allowed (the Out lane takes only a small knob,
// the Out lane's own cells never move) the control follows the pointer unsnapped and a release sends it back.
void CardLayoutOnCardEditor::dragLaneTo(juce::Point<int> pointer) {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return;
    const auto& plan = body->getPlan();
    const int cell = drag_.cell;
    const auto key = cells_[(size_t)cell].key;
    const int own = cells_[(size_t)cell].section;
    const auto now = laneViewNow();
    if (now.slots.empty())
        return;
    const auto inGrid = pointer - gridOrigin(plan, now, own);
    const int lane = laneAtX(now, inGrid.x);
    const int section = now.laneSections[(size_t)lane];
    const int slot = slotAt(now, lane, key, inGrid);
    const auto preview = cardbody::previewLaneMove(plan, key, section, slot, card_->bodyGeometry().contentW);
    drag_.lane.valid = preview.valid;
    drag_.lane.widens = preview.valid && preview.widens;
    drag_.lane.section = section;
    drag_.lane.slot = slot;
    drag_.target = preview.valid ? section : own;
    const int newDrop = preview.valid && section != own ? section : -1;
    if (newDrop != dropSection_) {
        dropSection_ = newDrop;
        repaint();
    }
    guides_.clear();
    if (!preview.valid) {
        restoreBaseline();
        drag_.lane.chip = {};
        moveCellTo(cell, drag_.startRect.withPosition(pointer - drag_.pressOffset));
        return;
    }
    previewLaneCells(now, preview);
    drag_.lane.chip =
        laneName(section, lane) + ", slot " + juce::String(slot + 1) + (preview.widens ? ", card widens" : "");
}

// Every cell of the lane grid to where the preview has it: its place at the press moved by what the preview moved it.
void CardLayoutOnCardEditor::previewLaneCells(const cardbody::LaneGridView& now, const cardbody::LanePreview& preview) {
    const auto movedBy = [&](int i) {
        const auto* was = laneCellFor(now, cells_[(size_t)i].key);
        const auto* will = laneCellFor(preview.view, cells_[(size_t)i].key);
        return was != nullptr && will != nullptr ? will->rect.getPosition() - was->rect.getPosition()
                                                 : juce::Point<int>();
    };
    for (int i = 0; i < (int)cells_.size() && i < (int)drag_.baseline.size(); ++i)
        if (i != drag_.cell)
            glideNeighbourTo(i, drag_.baseline[(size_t)i].translated(movedBy(i).x, movedBy(i).y));
    const auto dropped = drag_.baseline[(size_t)drag_.cell].translated(movedBy(drag_.cell).x, movedBy(drag_.cell).y);
    drag_.droppedRect = dropped;
    moveCellTo(drag_.cell, dropped);
}

// The layout the release would write: the control moved to the slot the preview shows. Nothing when the preview is not
// a drop, or the slot is the one the control stands in.
std::optional<CardLayout> CardLayoutOnCardEditor::laneDropLayout() const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || !drag_.lane.valid || drag_.cell < 0 || drag_.cell >= (int)cells_.size())
        return std::nullopt;
    return moveLaneItem(body->explicitLayout(), body->getPlan(), cells_[(size_t)drag_.cell].key, drag_.lane.section,
                        drag_.lane.slot);
}

// ONE write: the card is rebuilt from the moved layout (widened when the lanes need it) and the controls glide from
// where the preview drew them to where the card put them, which is the same place.
void CardLayoutOnCardEditor::commitLaneDrop(int cell, const CardLayout& layout, const LaneDrag& lane) {
    if (cell < 0 || cell >= (int)cells_.size() || closed_)
        return;
    const auto caption = cells_[(size_t)cell].caption;
    const auto slotName = lane.chip.upToFirstOccurrenceOf(", card widens", false, false);
    clearLaneMarks();
    writeLayout(layout);
    announce(caption + " moved to " + slotName);
}

} // namespace synth::ui
