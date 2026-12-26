// CardLayoutOnCardEditorLaneDrag.cpp -- dragging a control of a lane card. The control snaps to the lane slot under the
// pointer: the lane is the one under the pointer's x, the slot is counted among that lane's other cells by the
// pointer's column and row. The preview is the lane grid's own (previewLaneMove), so the neighbours glide to where the
// lane packer will put them and the release writes exactly that: ONE layout write, which rebuilds the card (widened
// when the lanes need more room, with the neighbouring cards made room for inside the same undo step by the source's
// write). docs/layout/module-card-layout.md#lane-presentation.
#include "CardLayoutOnCardEditor.h"
#include "OnCardLaneMove.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneTitle.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/PointerState.h"
#include <algorithm>
#include <limits>

namespace synth::ui {

namespace {

const juce::String kCardKey = "card";
const juce::String kLanePrefix = "lane:"; // lane:<section id>:<d|h|r>
// How far past its place at rest the lit lane keeps the drag, while the pointer is still inside it as drawn.
constexpr int kLaneHoldMargin = 8;

juce::String laneKey(const CardBodyPlan::Section& s, const char* part) { return kLanePrefix + s.id + ":" + part; }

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

// How far the Sync button on lane `planSection`'s title moves from one view to the other: with the lane's right end.
juce::Point<int> titleSyncShift(const cardbody::LaneGridView& now, const cardbody::LaneGridView& then,
                                int planSection) {
    const auto rectIn = [planSection](const cardbody::LaneGridView& view) {
        const auto at = std::find(view.laneSections.begin(), view.laneSections.end(), planSection);
        return at == view.laneSections.end() ? juce::Rectangle<int>()
                                             : view.chrome[(size_t)(at - view.laneSections.begin())].titleSync;
    };
    return rectIn(then).getPosition() - rectIn(now).getPosition();
}

} // namespace

cardbody::LaneGridView CardLayoutOnCardEditor::laneViewNow() const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    return body != nullptr ? cardbody::laneGridView(body->getPlan(), laidOutContentWidth()) : cardbody::LaneGridView();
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
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr || planSection < 0 || planSection >= (int)body->getPlan().sections.size())
        return {};
    const auto& section = body->getPlan().sections[(size_t)planSection];
    if (section.hasHeader() && section.title.has_value() && section.title->trim().isNotEmpty())
        return section.title->trim() + " lane";
    return "Lane " + juce::String(lane + 1);
}

// The lane's strip of the grid on the card: its slot's width, from the title band down through the band.
juce::Rectangle<int> CardLayoutOnCardEditor::laneAreaOf(int planSection) const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr)
        return {};
    const auto view = laneViewNow();
    const auto at = std::find(view.laneSections.begin(), view.laneSections.end(), planSection);
    if (at == view.laneSections.end())
        return {};
    const auto slot = view.slots[(size_t)(at - view.laneSections.begin())];
    const auto origin = gridOrigin(body->getPlan(), view, planSection);
    juce::Rectangle<int> area{slot.getX(), origin.y, slot.getWidth(), view.titleBand + view.band};
    // A previewed or gliding lane is lit and dimmed where its title is drawn now, not where the layout has it.
    if (const auto* header = body->getPlan().sections[(size_t)planSection].header;
        header != nullptr && cardHeld_ && !header->getBounds().isEmpty()) {
        const auto rest = view.chrome[(size_t)(at - view.laneSections.begin())].header;
        area.setX(area.getX() + header->getX() - rest.getX());
        area.setWidth(area.getWidth() + header->getWidth() - rest.getWidth());
    }
    return area;
}

// A drag of a lane control that begins with Shift held places it freely instead (LaneNudge.cpp).
bool CardLayoutOnCardEditor::beginLaneDrag() {
    if (!cells_[(size_t)drag_.cell].lane || !currentModifiers().isShiftDown())
        return false;
    const auto spot = laneFreeSpotOf(cells_[(size_t)drag_.cell].key);
    if (!spot)
        return false;
    drag_.lane.startNudge = spot->shown;
    drag_.lane.nudge = spot->shown;
    return true;
}

// The pointer is over a lane: the control snaps to the slot it would take, the neighbours glide to where the packer
// puts them, and the dashed slot and its chip say so. Where no drop is allowed (the Out lane takes only a small knob,
// the Out lane's own cells never move) the control follows the pointer unsnapped and a release sends it back.
void CardLayoutOnCardEditor::dragLaneTo(juce::Point<int> pointer) {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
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
    // The lanes' places at rest decide, so a border that moves as a lane makes room never moves the target. The lit
    // lane keeps the drag a few px past its rest edge while the pointer is still inside it as drawn, so a pointer
    // resting on the border does not flicker between two lanes; only a few px, as a lane gaining a column can be drawn
    // over most of its neighbour, which must stay reachable.
    const bool held = [&] {
        const int lit = drag_.lane.drawnLane;
        if (!drag_.lane.valid || lit < 0 || lit >= (int)now.slots.size())
            return false;
        const auto rest = now.slots[(size_t)lit];
        const int from = std::max(drag_.lane.drawnSlot.getX(), rest.getX() - kLaneHoldMargin);
        const int to = std::min(drag_.lane.drawnSlot.getRight(), rest.getRight() + kLaneHoldMargin);
        return inGrid.x >= from && inGrid.x < to;
    }();
    const int lane = held ? drag_.lane.drawnLane : laneAtX(now, inGrid.x);
    const int section = now.laneSections[(size_t)lane];
    const int slot = slotAt(now, lane, key, inGrid);
    const int room = section != own ? cardbody::kLaneHoverRoom : 0; // another lane makes room; its own stays at rest
    const auto preview =
        cardbody::previewLaneMove(plan, key, section, slot, laidOutContentWidth(), room,
                                  [this](int lanesWidth) { return source_->fittedWidthForLanes(lanesWidth); });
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
    drag_.lane.drawnLane = preview.valid ? lane : -1;
    drag_.lane.drawnSlot = preview.valid ? preview.view.slots[(size_t)lane] : juce::Rectangle<int>();
    if (!preview.valid) {
        restoreBaseline();
        drag_.lane.chip = {};
        drag_.lane.spoken = {};
        moveCellTo(cell, drag_.startRect.withPosition(pointer - drag_.pressOffset));
        return;
    }
    previewLaneCells(now, preview);
    // The chip names the lane only (the lit slot shows where in it; the card visibly widens, so no suffix says so); a
    // screen reader, which sees no slot, hears it.
    drag_.lane.chip = laneName(section, lane);
    drag_.lane.spoken = laneName(section, lane) + ", slot " + juce::String(slot + 1);
}

// Every cell of the lane grid to where the preview has it: its place at the press moved by what the preview moved it.
void CardLayoutOnCardEditor::previewLaneCells(const cardbody::LaneGridView& now, const cardbody::LanePreview& preview) {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr)
        return;
    const int gridTop = body->getPlan().sections[(size_t)cells_[(size_t)drag_.cell].section].cellTop - now.titleBand;
    const auto area = surface()->freePlaceArea();
    // A freely placed cell is drawn cut to the card, as it will be on the card as the drop leaves it.
    const auto drawn = [&](const cardbody::LaneCellView& cell, int widthBy, int heightBy) {
        const auto packed = cell.packed.translated(0, gridTop);
        const auto room = area.withSize(area.getWidth() + widthBy, area.getHeight() + heightBy);
        return cell.packed.getPosition() +
               cardbody::clampFreeNudge(packed, room, cell.rect.getPosition() - cell.packed.getPosition());
    };
    const auto movedBy = [&](int i) {
        const auto* was = laneCellFor(now, cells_[(size_t)i].key);
        const auto* will = laneCellFor(preview.view, cells_[(size_t)i].key);
        if (was == nullptr || will == nullptr)
            return juce::Point<int>();
        return drawn(*will, preview.view.cardWidth - now.cardWidth,
                     preview.view.titleBand + preview.view.band - now.titleBand - now.band) -
               drawn(*was, 0, 0);
    };
    // Where cell `i` goes: its lane's repack, or (a mode row or footer control) with the card's new edge.
    const auto target = [&](int i) {
        const auto& stood = drag_.baseline[(size_t)i];
        if (laneCellFor(now, cells_[(size_t)i].key) != nullptr)
            return stood.translated(movedBy(i).x, movedBy(i).y);
        const auto& plan = surface()->getCardBody()->getPlan();
        const int own = cells_[(size_t)i].section;
        if (const int sync = cardbody::laneTitleSyncOf(plan, own);
            sync >= 0 && plan.items[(size_t)sync].key() == cells_[(size_t)i].key)
            return stood + titleSyncShift(now, preview.view, own);
        const int gridBottom = plan.sections[(size_t)cells_[(size_t)drag_.cell].section].cellBottom;
        return laneContentRect(stood, preview.view.cardWidth - now.cardWidth,
                               preview.view.titleBand + preview.view.band - now.titleBand - now.band, gridBottom);
    };
    for (int i = 0; i < (int)cells_.size() && i < (int)drag_.baseline.size(); ++i)
        if (i != drag_.cell)
            glideNeighbourTo(i, target(i));
    const auto dropped = drag_.baseline[(size_t)drag_.cell].translated(movedBy(drag_.cell).x, movedBy(drag_.cell).y);
    drag_.droppedRect = dropped;
    moveCellTo(drag_.cell, dropped);
    previewLaneChrome(now, preview);
}

// The layout the release would write: the control moved to the slot the preview shows. Nothing when the preview is not
// a drop, or the slot is the one the control stands in.
std::optional<CardLayout> CardLayoutOnCardEditor::laneDropLayout() const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr || !drag_.lane.valid || drag_.cell < 0 || drag_.cell >= (int)cells_.size())
        return std::nullopt;
    return moveLaneItem(source_->currentLayout(), body->getPlan(), cells_[(size_t)drag_.cell].key, drag_.lane.section,
                        drag_.lane.slot);
}

// ONE write: the card is rebuilt from the moved layout (widened when the lanes need it) and the controls glide from
// where the preview drew them to where the card put them, which is the same place.
void CardLayoutOnCardEditor::commitLaneDrop(int cell, const CardLayout& layout, const LaneDrag& lane) {
    if (cell < 0 || cell >= (int)cells_.size() || closed_)
        return;
    const auto caption = cells_[(size_t)cell].caption;
    const auto spoken = lane.spoken;
    writeLayout(layout);
    announce(caption + " moved to " + spoken);
}

// ---- The lane card's own parts and its edge ------------------------------------------------------------------
//
// Each lane's title, divider and rule, the views and loose widgets, and the card's edge move on the same frames as the
// controls: in the drag preview, on Esc, and from where they were drawn to where a drop, an Alt+arrow, an undo or a
// redo puts them. While the card is drawn at a size other than its laid-out one its layout is held, so the glide alone
// places its content.

bool CardLayoutOnCardEditor::isLaneCard() const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr)
        return false;
    const auto& sections = body->getPlan().sections;
    return std::any_of(sections.begin(), sections.end(), [](const auto& s) { return s.lane; });
}

bool CardLayoutOnCardEditor::isLaneKey(const juce::String& key) {
    return key == kCardKey || key.startsWith(kLanePrefix);
}

// Looked up by section id on every move: a write rebuilds the card and its parts.
juce::Component* CardLayoutOnCardEditor::laneComponentOf(const juce::String& key) const {
    if (key == kCardKey)
        return card_.getComponent();
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr)
        return nullptr;
    for (const auto& s : body->getPlan().sections) {
        if (!s.lane)
            continue;
        if (key == laneKey(s, "d"))
            return s.divider;
        if (key == laneKey(s, "h"))
            return s.header;
        if (key == laneKey(s, "r"))
            return s.titleRule;
    }
    return nullptr;
}

juce::Rectangle<int> CardLayoutOnCardEditor::laneKeyRect(const juce::String& key) const {
    const auto* component = laneComponentOf(key);
    return component != nullptr ? component->getBounds() : juce::Rectangle<int>();
}

void CardLayoutOnCardEditor::moveLaneKeyTo(const juce::String& key, juce::Rectangle<int> rect) {
    if (key == kCardKey)
        drawCardAt(rect);
    else if (auto* component = laneComponentOf(key))
        component->setBounds(rect);
    else
        return;
    groupShapes_[key] = rect;
    repaint(); // the drop marks are painted from where the lanes are drawn
}

void CardLayoutOnCardEditor::readLaneShapes(std::map<juce::String, juce::Rectangle<int>>& into) const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr)
        return;
    into[kCardKey] = card_->getBounds();
    const auto& sections = body->getPlan().sections;
    for (int i = 0; i < (int)sections.size(); ++i) {
        const auto& s = sections[(size_t)i];
        if (s.lane)
            for (const auto* part : {"d", "h", "r"})
                if (const auto rect = laneKeyRect(laneKey(s, part)); !rect.isEmpty())
                    into[laneKey(s, part)] = rect;
        if (s.visible)
            for (const auto& view : collectViews(*surface(), i))
                into["view:" + juce::String((int)view.view)] = view.rect;
    }
    for (const auto& [key, component, section] : chromeOf())
        into[key] = component->getBounds();
}

void CardLayoutOnCardEditor::drawCardAt(juce::Rectangle<int> bounds) {
    if (card_ == nullptr || card_->getBounds() == bounds)
        return;
    if (!cardHeld_) {
        cardHeld_ = true;
        cardRest_ = card_->getBounds();
    }
    if (bounds.getWidth() > card_->getWidth()) { // a card growing over its neighbour is drawn above it
        card_->toFront(false);
    }
    surface()->setLayoutHeld(true);
    const juce::ScopedValueSetter<bool> sizing(sizingCard_, true);
    card_->setBounds(bounds);
}

void CardLayoutOnCardEditor::settleCard() {
    if (!cardHeld_)
        return;
    cardHeld_ = false;
    if (card_ == nullptr)
        return;
    surface()->setLayoutHeld(false);
    const juce::ScopedValueSetter<bool> sizing(sizingCard_, true);
    card_->setBounds(cardRest_);
    card_->resized();
}

void CardLayoutOnCardEditor::settleCardIfHome() {
    if (cardHeld_ && card_ != nullptr && card_->getBounds() == cardRest_)
        settleCard();
}

int CardLayoutOnCardEditor::laidOutContentWidth() const {
    if (card_ == nullptr)
        return 0;
    return surface()->bodyGeometry().contentW - (cardHeld_ ? card_->getWidth() - cardRest_.getWidth() : 0);
}

void CardLayoutOnCardEditor::glideKeyTo(const juce::String& key, juce::Rectangle<int> want) {
    auto& shown = drag_.keyShown[key];
    if (shown == want || want.isEmpty())
        return;
    shown = want;
    const auto from = keyRectOf(key);
    glidePreviewTo(key, from.isEmpty() ? want : from, want);
}

// What the mode row, a view or a footer part does when the card's right edge moves: one narrower than the content and
// centred stays centred, a part on the right goes with the edge, one spanning the card stretches, and anything under
// the lane grid moves down with its bottom.
juce::Rectangle<int> CardLayoutOnCardEditor::laneContentRect(juce::Rectangle<int> stood, int widthChange,
                                                             int heightChange, int gridBottom) const {
    const int width = card_->getWidth() - (cardHeld_ ? card_->getWidth() - cardRest_.getWidth() : 0);
    const int half = width / 2;
    const bool centredNarrow =
        std::abs(stood.getCentreX() - half) <= 1 && stood.getWidth() < width - 2 * cardbody::kContentMargin - 1;
    if (centredNarrow)
        stood.translate(widthChange / 2, 0);
    else if (stood.getWidth() > half)
        stood.setWidth(stood.getWidth() + widthChange);
    else if (stood.getCentreX() > half)
        stood.translate(widthChange, 0);
    if (stood.getY() >= gridBottom)
        stood.translate(0, heightChange);
    return stood;
}

// The drag preview of everything that is not a cell: each lane's parts where the packer will draw them, the card as
// wide as the lanes will need, and what else follows its edge.
void CardLayoutOnCardEditor::previewLaneChrome(const cardbody::LaneGridView& now,
                                               const cardbody::LanePreview& preview) {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr || drag_.cell < 0)
        return;
    const auto& sections = body->getPlan().sections;
    const auto& own = sections[(size_t)cells_[(size_t)drag_.cell].section];
    const int gridTop = own.cellTop - now.titleBand;
    const int gridBottom = own.cellBottom;
    const int dw = preview.view.cardWidth - now.cardWidth;
    const int dh = preview.view.titleBand + preview.view.band - now.titleBand - now.band;
    std::map<juce::String, juce::Rectangle<int>> wanted;
    for (size_t lane = 0; lane < preview.view.chrome.size(); ++lane) {
        const auto& s = sections[(size_t)preview.view.laneSections[lane]];
        const auto& rects = preview.view.chrome[lane];
        wanted[laneKey(s, "d")] = rects.divider.translated(0, gridTop);
        wanted[laneKey(s, "h")] = rects.header.translated(0, gridTop);
        wanted[laneKey(s, "r")] = rects.titleRule.translated(0, gridTop);
    }
    previewCardGrowth(dw, dh, gridBottom, wanted);
}

// The card grown by (dw, dh) from its press size, and everything that follows its edge: each lane part to its place in
// `wanted`, the rest by laneContentRect. The card's full-width blocks follow the card itself (layoutHeldBlocks).
void CardLayoutOnCardEditor::previewCardGrowth(int dw, int dh, int gridBottom,
                                               const std::map<juce::String, juce::Rectangle<int>>& wanted) {
    for (const auto& [key, stood] : drag_.keyBaseline) {
        if (key.startsWith(kLanePrefix)) {
            if (const auto at = wanted.find(key); at != wanted.end())
                glideKeyTo(key, at->second);
        } else if (key == kCardKey) {
            glideKeyTo(key, stood.withSize(stood.getWidth() + dw, stood.getHeight() + dh));
        } else {
            glideKeyTo(key, laneContentRect(stood, dw, dh, gridBottom));
        }
    }
}

// What a width preview is measured from, read once before the first previewWidth: where every part and the card stand,
// and a cell in a lane (-1 on a card without lanes).
void CardLayoutOnCardEditor::beginWidthPreview() {
    drag_ = {};
    if (card_ == nullptr)
        return;
    readKeyBaseline();
    drag_.keyBaseline[kCardKey] = card_->getBounds();
    drag_.keyShown = drag_.keyBaseline;
    for (const auto& c : cells_)
        drag_.baseline.push_back(c.rect);
    drag_.shown = drag_.baseline;
    const auto now = laneViewNow();
    for (int i = 0; i < (int)cells_.size(); ++i)
        if (laneCellFor(now, cells_[(size_t)i].key) != nullptr)
            drag_.cell = i;
}

// Every part to where a card `widthChange` wider than at beginWidthPreview has it, with nothing written: a lane card's
// cells and lane parts by the lane grid at that width, everything else by laneContentRect. Safe to call again with
// another change while the parts are still gliding.
void CardLayoutOnCardEditor::previewWidth(int widthChange) {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr || drag_.baseline.size() != cells_.size())
        return;
    if (drag_.cell >= 0) {
        cardbody::LanePreview preview;
        preview.valid = true;
        preview.view = cardbody::laneGridView(body->getPlan(), laidOutContentWidth() + widthChange);
        previewLaneCells(laneViewNow(), preview);
        return;
    }
    for (int i = 0; i < (int)cells_.size(); ++i)
        glideNeighbourTo(i, laneContentRect(drag_.baseline[(size_t)i], widthChange, 0, card_->getHeight()));
    previewCardGrowth(widthChange, 0, card_->getHeight(), {});
}

} // namespace synth::ui
