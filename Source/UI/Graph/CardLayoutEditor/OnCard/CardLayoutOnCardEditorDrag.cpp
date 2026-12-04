// CardLayoutOnCardEditorDrag.cpp -- picking a control up, dragging it (the real widget moves with its
// outline), snapping to guides, dropping it (the neighbours it lands on are pushed aside) and writing the
// result. A write rebuilds the card, so the glide that follows runs on the rebuilt card's widgets, from
// where everything stood to where the layout put it. docs/layout/module-card-layout.md#editing-a-layout.
#include "CardLayoutOnCardEditor.h"
#include "OnCardCells.h"
#include "OnCardLayoutMath.h"
#include "UI/Graph/CanvasEdgeScroll/CanvasEdgeScrollDriver.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardLayoutEditor/BuiltInCardLayoutSource.h"
#include "UI/Graph/GraphEditor/GraphEditor.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include "UI/Layout/DragCursor.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <utility>

namespace synth::ui {

namespace {

constexpr int kDragThreshold = 3;
constexpr double kPushMs = 160.0;
constexpr double kSettleMs = 140.0;
constexpr double kHideZoneFadeMs = 120.0;
constexpr double kDropFadeMs = 120.0; // the dim and the slot ease in and out like the hide area
constexpr float kDimAlpha = 0.55f;    // how far a group that is not the target gives way
constexpr float kSlotWash = 0.10f;
constexpr float kSlotGrow = 2.0f; // the dashed frame stands this far outside the control's own cell
constexpr float kChipHeight = 16.0f;
constexpr float kChipGap = 2.0f;
// The origin of a control new to the card: it was never anywhere.
const juce::Rectangle<int> kNowhereRect(-100000, -100000, 0, 0);

juce::Rectangle<int> lerpRect(juce::Rectangle<int> from, juce::Rectangle<int> to, float t) {
    return AnimationDriver::lerpBounds(from, to, t);
}

} // namespace

std::vector<int> CardLayoutOnCardEditor::cellsOfSection(int section) const {
    std::vector<int> indices;
    for (int i = 0; i < (int)cells_.size(); ++i)
        if (cells_[(size_t)i].section == section)
            indices.push_back(i);
    return indices;
}

// Inside the section's content width, never above its top, and no lower than one cell below its last
// row, so a drop can make the section grow by a row but not fling a control off the card.
juce::Rectangle<int> CardLayoutOnCardEditor::clampToTarget(int section, juce::Rectangle<int> rect) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return rect;
    const auto clamped = oncard::clampToLimits(rect, limitsFor(*body, section, card_->bodyGeometry()));
    return clamped.withY(std::min(clamped.getY(), body->getPlan().sections[(size_t)section].cellBottom));
}

juce::Rectangle<int> CardLayoutOnCardEditor::clampToSection(int cell, juce::Rectangle<int> rect) const {
    return clampToTarget(cells_[(size_t)cell].section, rect);
}

// The group's strip of the card: from its header down to the next group (or the card's bottom).
juce::Rectangle<int> CardLayoutOnCardEditor::sectionArea(int section) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return {};
    const auto& sections = body->getPlan().sections;
    if (sections[(size_t)section].lane)
        return laneAreaOf(section);
    const auto topOf = [&sections](int i) {
        const auto& s = sections[(size_t)i];
        return s.cellTop - (s.hasHeader() ? cardbody::kSectionHeaderHeight : 0);
    };
    int bottom = cardArea().getBottom();
    for (int i = section + 1; i < (int)sections.size(); ++i)
        if (sections[(size_t)i].visible && !sections[(size_t)i].footer && sections[(size_t)i].tabGroup < 0) {
            bottom = topOf(i);
            break;
        }
    const int top = topOf(section);
    return {0, top, cardArea().getWidth(), std::max(0, bottom - top)};
}

// The group a drag at `y` is over. Groups stand flush, so a group has no room under its last row: the upper half of
// the next group's header counts as that strip, where a drop starts a new row at the end of the group above.
int CardLayoutOnCardEditor::dropSectionAt(int y) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    const int section = editableSectionAt(y);
    if (body == nullptr || section < 0)
        return section;
    const auto& sections = body->getPlan().sections;
    const auto& s = sections[(size_t)section];
    if (!s.hasHeader() || y >= s.cellTop - cardbody::kSectionHeaderHeight / 2)
        return section;
    for (int i = section - 1; i >= 0; --i)
        if (sections[(size_t)i].visible && !sections[(size_t)i].footer && sections[(size_t)i].tabGroup < 0)
            return i;
    return section;
}

// A control's home keeps its position but takes the size the control has now (a fader swapped for a knob).
juce::Rectangle<int> CardLayoutOnCardEditor::homeRectOf(int cell) const {
    const auto& c = cells_[(size_t)cell];
    const auto home = homes_.find(c.key);
    return home == homes_.end() ? c.rect : c.rect.withPosition(home->second.getPosition());
}

// After a write of our own the controls keep their homes (the push it made is not a choice of the user's);
// after anything else (opening, an undo or redo, a tab switch) every control's home is where it stands.
void CardLayoutOnCardEditor::refreshHomes() {
    std::map<juce::String, juce::Rectangle<int>> homes, origins;
    std::map<juce::String, int> tops;
    std::map<juce::String, std::pair<int, int>> frames;
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    const auto topOf = [body](int section) {
        return body != nullptr ? body->getPlan().sections[(size_t)section].cellTop : 0;
    };
    for (const auto& c : cells_) {
        const auto kept = homes_.find(c.key);
        const auto first = origins_.find(c.key);
        const auto frame = frameTops_.find(c.key);
        const auto originFrame = originFrames_.find(c.key);
        const int top = topOf(c.section);
        const int shift = keepHomes_ && frame != frameTops_.end() ? top - frame->second : 0;
        homes[c.key] = keepHomes_ && kept != homes_.end() ? kept->second.translated(0, shift) : c.rect;
        tops[c.key] = top;
        if (keepHomes_ && first != origins_.end() && originFrame != originFrames_.end()) {
            const int originTop = topOf(originFrame->second.first);
            origins[c.key] = first->second.translated(0, originTop - originFrame->second.second);
            frames[c.key] = {originFrame->second.first, originTop};
        } else {
            origins[c.key] = c.rect;
            frames[c.key] = {c.section, top};
        }
    }
    homes_ = std::move(homes);
    origins_ = std::move(origins);
    frameTops_ = std::move(tops);
    originFrames_ = std::move(frames);
}

// Where the other cells of `section` stand once `dropped` lands (`start` is where the dropped control stood;
// `except` its cell, or -1 for a control new to the card): crowded cells are pushed aside from where they
// stand now, then every cell that was pushed away from its home goes back when the home is free.
std::vector<juce::Rectangle<int>> CardLayoutOnCardEditor::pushedNeighbours(int section, int except,
                                                                           juce::Rectangle<int> dropped,
                                                                           juce::Rectangle<int> start) const {
    std::vector<juce::Rectangle<int>> standing, homes, origins;
    for (int i : cellsOfSection(section))
        if (i != except) {
            standing.push_back(cells_[(size_t)i].rect);
            homes.push_back(homeRectOf(i));
            origins.push_back(origins_.at(cells_[(size_t)i].key)
                                  .withSize(cells_[(size_t)i].rect.getWidth(), cells_[(size_t)i].rect.getHeight()));
        }
    const auto limits = limitsFor(*card_->getCardBody(), section, card_->bodyGeometry());
    const auto droppedOrigin = except >= 0 ? origins_.at(cells_[(size_t)except].key) : kNowhereRect;
    return oncard::returnHome(oncard::pushAside(dropped, start, standing, limits), homes, origins, dropped,
                              droppedOrigin);
}

void CardLayoutOnCardEditor::pressOn(const juce::String& key, const juce::MouseEvent& e) {
    flushNudge();
    if (finishGlide_)
        std::exchange(finishGlide_, nullptr)();
    const int cell = indexOfCell(key);
    if (cell < 0 || closed_ || cells_[(size_t)cell].panelOnly)
        return;
    if (marksKey_ != key)
        clearLaneMarks();
    drag_ = {};
    drag_.cell = cell;
    drag_.pressed = true;
    drag_.pressPoint = e.getEventRelativeTo(this).getPosition();
    drag_.startRect = cells_[(size_t)cell].rect;
    drag_.pressOffset = drag_.pressPoint - drag_.startRect.getPosition();
    drag_.target = cells_[(size_t)cell].section;
    for (const auto& c : cells_)
        drag_.baseline.push_back(c.rect);
    drag_.shown = drag_.baseline;
    readKeyBaseline();
}

// The grab point stays under the pointer: the offset was taken once at the press, in this overlay's
// coordinates, because the outline under the pointer moves with it.
void CardLayoutOnCardEditor::dragTo(const juce::MouseEvent& e) {
    if (!drag_.pressed)
        return;
    auto pointer = e.getEventRelativeTo(this).getPosition();
    if (!drag_.moving) {
        if (pointer.getDistanceFrom(drag_.pressPoint) < kDragThreshold)
            return;
        drag_.moving = true;
        escapeKey_.arm(*this, [this] { cancelDrag(); });
        drag_.lane.nudging = beginLaneDrag();
        if (!drag_.lane.nudging) {
            setHideZoneShown(true);
            showDropTarget(true);
        }
        if (auto* outline = getOutlineForTest(cells_[(size_t)drag_.cell].key)) {
            outline->setLift(1.0f);
            showDragCursor(*outline);
        }
    }
    if (drag_.lane.nudging) { // Shift: the control moves inside its own cell, never to another slot
        dragLaneNudge(pointer);
        return;
    }
    followControlDrag(e); // held at the edge of the canvas view, the canvas scrolls and the control stays under it
    // The control is placed at the pointer kept inside the canvas view; the canvas scrolling brings the hide area up.
    pointer = keptInCanvasView(pointer);
    // Below the card the control stays where it last was (in the card) and a release hides it; back above the
    // edge it follows the pointer again.
    const bool below = pointer.y > cardArea().getBottom();
    if (below != drag_.hiding) {
        drag_.hiding = below;
        hideZone_.setActive(below);
        if (!below)
            leaveHideZone();
    }
    if (below) {
        // Only the hide area is lit: a group washed on the way down must not stay lit, and a release here is a
        // hide (drag_.hiding is read first), never a move into that group.
        drag_.target = cells_[(size_t)drag_.cell].section;
        dropSection_ = -1;
        guides_.clear();
        restoreBaseline();
        enterHideZone();
        updateDropSlot();
        repaint();
        return;
    }
    if (cells_[(size_t)drag_.cell].lane) { // a lane control snaps to the lane slot under the pointer
        dragLaneTo(pointer);
        updateDropSlot();
        repaint();
        return;
    }
    // The control may leave its group for another one: the group under the pointer is the one it would land in.
    const int own = cells_[(size_t)drag_.cell].section;
    const int under = cardArea().contains(pointer) ? dropSectionAt(pointer.y) : -1;
    drag_.target = under >= 0 ? under : own;
    const int newDrop = drag_.target != own ? drag_.target : -1;
    if (newDrop != dropSection_) {
        dropSection_ = newDrop;
        repaint();
    }
    std::vector<juce::Rectangle<int>> others;
    for (int i : cellsOfSection(drag_.target))
        if (i != drag_.cell)
            others.push_back(drag_.baseline[(size_t)i]);
    const auto raw = drag_.startRect.withPosition(pointer - drag_.pressOffset);
    const auto snapped = oncard::snapDraggedRect(raw, others, !e.mods.isCommandDown());
    const auto rect = clampToTarget(drag_.target, snapped.rect);
    previewRowDrop(rect, pointer, rect == snapped.rect ? snapped.guides : std::vector<oncard::Guide>{});
    updateDropSlot();
    repaint();
}

// Where the drop would leave everything, planned from the cells as they stood at the press (so a neighbour
// pushed aside returns the moment the dragged control moves off it) and shown live: the neighbours move to their
// planned rects and the dragged control sits on its row. The release writes this plan, so it equals the preview.
// A control going to another group is planned at the size that group gives it.
void CardLayoutOnCardEditor::previewRowDrop(juce::Rectangle<int> rect, juce::Point<int> pointer,
                                            const std::vector<oncard::Guide>& snapGuides) {
    const int cell = drag_.cell;
    const int target = drag_.target;
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return;
    std::vector<int> indices;
    std::vector<juce::Rectangle<int>> others;
    oncard::DropContext context;
    if (target == cells_[(size_t)cell].section)
        context.vacated = drag_.baseline[(size_t)cell];
    if (const auto origin = origins_.find(cells_[(size_t)cell].key); origin != origins_.end())
        context.origin = origin->second;
    for (int i : cellsOfSection(target))
        if (i != cell) {
            indices.push_back(i);
            others.push_back(drag_.baseline[(size_t)i]);
            context.homes.push_back(homeRectOf(i));
        }
    const auto size =
        target != cells_[(size_t)cell].section ? addedCellSize(target, cells_[(size_t)cell].key) : juce::Point<int>();
    const auto limits = limitsFor(*body, target, card_->bodyGeometry());
    const auto drop =
        oncard::dropIntoRow(size.isOrigin() ? rect : rect.withSize(size.x, size.y), pointer, others, limits, context);
    drag_.placed.clear();
    for (size_t k = 0; k < indices.size(); ++k)
        drag_.placed.emplace_back(indices[k], drop.others[k]);
    if (target != cells_[(size_t)cell].section)
        planLeftGroup(cell);
    drag_.droppedRect = drop.dropped;
    const auto room = roomForDrop(target);
    for (int i = 0; i < (int)cells_.size(); ++i)
        if (i != cell) {
            const auto& stood = drag_.baseline[(size_t)i];
            glideNeighbourTo(
                i, placedRect(drag_.placed, i, stood).translated(0, stood.getY() >= room.top ? room.grow : 0));
        }
    glideRoomKeys(room);
    moveCellTo(cell, drop.dropped.withSize(rect.getWidth(), rect.getHeight()));
    if (drop.newRowAt >= 0)
        guides_ = {{false, drop.newRowAt, limits.minX, limits.maxX}};
    else
        guides_ = drop.dropped.getPosition() == rect.getPosition() ? snapGuides : std::vector<oncard::Guide>{};
}

// The group the dragged control is leaving: the controls it had pushed aside return home where that is free, and the
// row it leaves empty closes up, planned from the cells as they stood at the press.
void CardLayoutOnCardEditor::planLeftGroup(int cell) {
    std::vector<int> indices;
    std::vector<juce::Rectangle<int>> standing, homes;
    for (int i : cellsOfSection(cells_[(size_t)cell].section))
        if (i != cell) {
            indices.push_back(i);
            standing.push_back(drag_.baseline[(size_t)i]);
            homes.push_back(homeRectOf(i));
        }
    const auto left = oncard::leaveGroup(standing, homes, drag_.baseline[(size_t)cell]);
    for (size_t k = 0; k < indices.size(); ++k)
        drag_.placed.emplace_back(indices[k], left[k]);
}

// Every cell but the dragged one back where it stood at the press.
void CardLayoutOnCardEditor::restoreBaseline() {
    drag_.placed.clear();
    drag_.droppedRect = {};
    for (int i = 0; i < (int)cells_.size() && i < (int)drag_.baseline.size(); ++i)
        if (i != drag_.cell)
            glideNeighbourTo(i, drag_.baseline[(size_t)i]);
    glideRoomKeys({});
}

// A neighbour of the dragged control is to be at `want`: it glides there from where it is drawn now (reduced motion,
// or nothing on screen: at once). A cell already heading there is left alone, so the others never restart.
void CardLayoutOnCardEditor::glideNeighbourTo(int cell, juce::Rectangle<int> want) {
    if (cell < 0 || cell >= (int)cells_.size() || cell >= (int)drag_.shown.size() || drag_.shown[(size_t)cell] == want)
        return;
    drag_.shown[(size_t)cell] = want;
    glidePreviewTo(cells_[(size_t)cell].key, cells_[(size_t)cell].rect, want);
}

// `key` (a cell, a group's title or a view) glides from `from`, where it is drawn, to `want`: at once under reduced
// motion or with nothing on screen.
void CardLayoutOnCardEditor::glidePreviewTo(const juce::String& key, juce::Rectangle<int> from,
                                            juce::Rectangle<int> want) {
    std::erase_if(previewGlides_, [&key](const PreviewGlide& g) { return g.move.key == key; });
    if (closing_ || closed_ || !canAnimate() || prefersReducedMotion() || from == want) {
        moveKeyTo(key, want);
        return;
    }
    const auto now = juce::Time::getMillisecondCounterHiRes();
    if (previewGlides_.empty())
        previewClock_ = now;
    previewGlides_.push_back({{key, from, want, kPushMs, false}, now - previewClock_});
    glideFrame_ = [this](float elapsedMs) { stepPreviewGlides(elapsedMs); };
    finishGlide_ = [this] {
        glidePump_.stop();
        glideFrame_ = nullptr;
        stepPreviewGlides(1.0e9f);
    };
    glidePump_.run(
        kPushMs, [this] { stepPreviewGlides((float)(juce::Time::getMillisecondCounterHiRes() - previewClock_)); },
        [this] {
            finishGlide_ = nullptr;
            glideFrame_ = nullptr;
        });
}

void CardLayoutOnCardEditor::stepPreviewGlides(float elapsedMs) {
    for (const auto& g : previewGlides_)
        if (hasMoveTarget(g.move.key)) {
            const float t = juce::jlimit(0.0f, 1.0f, (elapsedMs - (float)g.startedMs) / (float)g.move.ms);
            moveKeyTo(g.move.key, lerpRect(g.move.from, g.move.to, easeOutCubic(t)));
        }
    std::erase_if(previewGlides_,
                  [elapsedMs](const PreviewGlide& g) { return (elapsedMs - (float)g.startedMs) >= (float)g.move.ms; });
}

// The drag is over: the neighbours stay drawn where they are, and the release's own glide (or Esc's) takes them on.
void CardLayoutOnCardEditor::stopPreviewGlides() {
    if (previewGlides_.empty())
        return;
    previewGlides_.clear();
    glidePump_.stop();
    glideFrame_ = nullptr;
    finishGlide_ = nullptr;
}

void CardLayoutOnCardEditor::moveCellTo(int cell, juce::Rectangle<int> rect) {
    auto& c = cells_[(size_t)cell];
    c.rect = rect;
    placeCell(c, rect.getPosition());
    if (auto* outline = getOutlineForTest(c.key))
        outline->setCell(rect);
    // A rider with an outline of its own (the ADSR's Sync while it picks the edited look) takes that outline along.
    for (const auto& rider : c.riders)
        for (const auto& other : cells_)
            if (&other != &c && rider.comp != nullptr && other.widget == rider.comp)
                if (auto* outline = getOutlineForTest(other.key))
                    outline->setCell(
                        other.rect.withPosition(rider.comp->getPosition() - other.widgetRel.getPosition()));
    if (hideProxy_ != nullptr && c.key == hideProxyKey_) {
        const auto drawn = c.drawnRect();
        hideProxy_->setBounds(drawn.withPosition(getLocalPoint(card_, drawn.getPosition())));
    }
}

void CardLayoutOnCardEditor::releaseOn(const juce::MouseEvent&) {
    if (!drag_.pressed)
        return;
    const bool moved = drag_.moving;
    const bool hide = drag_.hiding;
    const int target = drag_.target;
    const int cell = drag_.cell;
    const auto start = drag_.startRect;
    const auto dropped = drag_.droppedRect;
    const auto zoneFrom = drag_.zoneFrom;
    const auto baseline = std::move(drag_.baseline);
    const auto placed = std::move(drag_.placed);
    const auto lane = drag_.lane;
    const bool laneCell = cell >= 0 && cell < (int)cells_.size() && cells_[(size_t)cell].lane;
    std::optional<CardLayout> laneLayout;
    if (moved && !hide && laneCell && !lane.nudging) {
        laneLayout = laneDropLayout();
        if (!laneLayout) { // no slot to take, or the one it came from: it goes back, nothing is written
            drag_.baseline = baseline;
            cancelDrag();
            return;
        }
    }
    endDrag();
    if (moved && hide)
        hideDragged(cell, zoneFrom);
    else if (moved && laneCell && lane.nudging)
        commitLaneNudge(cell, start, lane.nudge, true);
    else if (laneLayout)
        commitLaneDrop(cell, *laneLayout, lane);
    else if (moved && !dropped.isEmpty() && target >= 0 && target != cells_[(size_t)cell].section)
        commitMoveToSection(cell, dropped, target, placed);
    else if (moved && !dropped.isEmpty())
        commitRowDrop(cell, start, placed, baseline, dropped);
}

// A control let go below the card goes the way Backspace takes it: shrinking away from where it was let go, to
// the More row, as one undo step.
void CardLayoutOnCardEditor::hideDragged(int cell, juce::Rectangle<int> zoneFrom) {
    if (cell < 0 || cell >= (int)cells_.size() || closed_)
        return;
    const auto caption = cells_[(size_t)cell].caption;
    if (hideProxy_ != nullptr)
        hideFromZone(cell, zoneFrom);
    else
        hideControl(cells_[(size_t)cell].key);
    announce(caption + " hidden");
}

// The "Drop to hide" area fades in when a drag starts and out when it ends: 120 ms, none under Reduce Motion.
void CardLayoutOnCardEditor::setHideZoneShown(bool shown) {
    hideZonePump_.stop();
    hideZone_.setActive(false);
    if (shown) {
        hideZone_.setVisible(true);
        hideZone_.toFront(false);
    }
    const float from = hideZone_.getAlpha();
    const float to = shown ? 1.0f : 0.0f;
    if (prefersReducedMotion() || !canAnimate() || from == to) {
        hideZone_.setAlpha(to);
        hideZone_.setVisible(shown);
        return;
    }
    const auto start = juce::Time::getMillisecondCounterHiRes();
    hideZonePump_.run(
        kHideZoneFadeMs,
        [this, from, to, start] {
            const auto t =
                (float)juce::jlimit(0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - start) / kHideZoneFadeMs);
            hideZone_.setAlpha(from + (to - from) * easeOutCubic(t));
        },
        [this, shown] { hideZone_.setVisible(shown); });
}

void CardLayoutOnCardEditor::endDrag() {
    stopPreviewGlides();
    endDragFollow();
    escapeKey_.disarm();
    guides_.clear();
    dropSection_ = -1;
    if (drag_.moving) {
        setHideZoneShown(false);
        showDropTarget(false);
    }
    laneBadge_.setVisible(false);
    if (drag_.cell >= 0 && drag_.cell < (int)cells_.size())
        if (auto* outline = getOutlineForTest(cells_[(size_t)drag_.cell].key)) {
            outline->setLift(0.0f);
            endDragCursor(*outline);
        }
    drag_ = {};
    refreshLaneMarks();
    repaint();
}

// Esc mid-drag: the control goes back where it was (140 ms, easing in as a thing sent back does) and
// nothing is written.
void CardLayoutOnCardEditor::cancelDrag() {
    if (!drag_.pressed)
        return;
    const int cell = drag_.cell;
    const auto start = drag_.startRect;
    const auto here = cells_[(size_t)cell].rect;
    const auto key = cells_[(size_t)cell].key;
    // The neighbours go home with it, from where they are drawn now.
    std::vector<Move> moves{{key, here, start, kSettleMs, true}};
    for (int i = 0; i < (int)cells_.size() && i < (int)drag_.baseline.size(); ++i)
        if (i != cell && cells_[(size_t)i].rect != drag_.baseline[(size_t)i])
            moves.push_back({cells_[(size_t)i].key, cells_[(size_t)i].rect, drag_.baseline[(size_t)i], kPushMs, false});
    const auto baseline = drag_.baseline;
    const bool still = closing_ || closed_ || !canAnimate() || prefersReducedMotion();
    for (const auto& [groupKey, home] : drag_.keyBaseline)
        if (keyRectOf(groupKey) != home) {
            if (still)
                moveKeyTo(groupKey, home);
            else
                moves.push_back({groupKey, keyRectOf(groupKey), home, kPushMs, false});
        }
    endDrag();
    if (closing_ || closed_ || !canAnimate() || prefersReducedMotion()) // no glide will run: home at once
        for (int i = 0; i < (int)cells_.size() && i < (int)baseline.size(); ++i)
            if (i != cell)
                moveCellTo(i, baseline[(size_t)i]);
    moveCellTo(cell, start);
    startGlide(std::move(moves));
    // A picture still on the hide zone glides back with the control, then goes.
    if (hideProxy_ != nullptr) {
        proxyReturning_ = finishGlide_ != nullptr;
        if (!proxyReturning_)
            dropHideProxy();
    }
}

// The final place of every cell in the dropped one's section, then ONE write: a drop that changes
// nothing (back where it started, nothing crowded) writes nothing.
void CardLayoutOnCardEditor::commitMove(int cell, juce::Rectangle<int> dropped, juce::Rectangle<int> start,
                                        bool announceMove) {
    if (cell < 0 || cell >= (int)cells_.size() || card_ == nullptr || card_->getCardBody() == nullptr)
        return;
    const int section = cells_[(size_t)cell].section;
    const auto indices = cellsOfSection(section);
    const auto pushed = pushedNeighbours(section, cell, dropped, start);

    std::vector<std::pair<int, juce::Rectangle<int>>> finals;
    std::vector<Move> moves;
    const auto caption = cells_[(size_t)cell].caption;
    bool changed = dropped != start;
    size_t next = 0;
    for (int i : indices) {
        const auto& c = cells_[(size_t)i];
        const auto target = i == cell ? dropped : pushed[next++];
        changed = changed || target != c.rect;
        finals.emplace_back(i, target);
        moves.push_back({c.key, c.rect, target, i == cell ? kSettleMs : kPushMs, false});
    }
    if (!changed) {
        moveCellTo(cell, start);
        return;
    }
    if (dropped != start)
        homes_[cells_[(size_t)cell].key] = dropped;
    {
        GlideHold hold(*this); // the drop's own glide below: the dropped control settles, the pushed ones move aside
        writeSection(section, finals);
    }
    if (announceMove)
        announce(oncard::describeMove(caption, dropped.getX() - start.getX(), dropped.getY() - start.getY()));
    startGlide(std::move(moves));
}

// The drop's plan written: every cell of the dropped one's section at its planned rect, then ONE write. A drop
// that changes nothing (back where it started, nobody moved) writes nothing.
void CardLayoutOnCardEditor::commitRowDrop(int cell, juce::Rectangle<int> start, const CellRects& placed,
                                           const std::vector<juce::Rectangle<int>>& baseline,
                                           juce::Rectangle<int> dropped) {
    if (cell < 0 || cell >= (int)cells_.size() || card_ == nullptr || card_->getCardBody() == nullptr)
        return;
    const int section = cells_[(size_t)cell].section;
    CellRects finals;
    std::vector<Move> moves;
    bool changed = dropped != start;
    for (int i : cellsOfSection(section)) {
        const auto& c = cells_[(size_t)i];
        const auto target = i == cell ? dropped : placedRect(placed, i, c.rect);
        changed = changed || (i < (int)baseline.size() && target != baseline[(size_t)i]);
        finals.emplace_back(i, target);
        moves.push_back({c.key, c.rect, target, i == cell ? kSettleMs : kPushMs, false});
    }
    if (!changed) {
        moveCellTo(cell, start);
        // Dragged back where it began: the neighbours still on their way home finish it.
        std::erase_if(moves, [this, cell](const Move& m) { return m.key == cells_[(size_t)cell].key; });
        startGlide(std::move(moves));
        return;
    }
    const auto caption = cells_[(size_t)cell].caption;
    homes_[cells_[(size_t)cell].key] = dropped;
    {
        GlideHold hold(*this);
        writeSection(section, finals);
    }
    announce(oncard::describeMove(caption, dropped.getX() - start.getX(), dropped.getY() - start.getY()));
    startGlide(std::move(moves));
}

namespace {
std::function<CardLayout(CardLayout, std::optional<int>)> showAs(const juce::String& paramId, CardWidget widget) {
    return [paramId, widget](CardLayout l, std::optional<int> section) {
        return withShowAs(std::move(l), paramId, widget, section);
    };
}
} // namespace

// A control shown as another widget (a fader for a knob) changes size, so its row is repacked in the same
// undo step as the change: the width it freed is reused, the width it needs is made. A group the card flows
// itself has nothing to repack.
void CardLayoutOnCardEditor::changeShowAs(const juce::String& paramId, CardWidget widget) {
    const int cell = indexOfCell(paramId);
    if (cell < 0 || source_ == nullptr || card_ == nullptr || card_->getCardBody() == nullptr)
        return editControl(paramId, showAs(paramId, widget));
    const auto before = cells_[(size_t)cell].rect;
    const auto cellsBefore = cells_;
    const auto shapesBefore = groupShapes_;
    const auto imageBefore = cardImage_;
    {
        // The resize and the repack of its row are one undo step and one glide, from where everything was drawn.
        GlideHold hold(*this);
        source_->beginGroupedWrite();
        editControl(paramId, showAs(paramId, widget));
        repackAfterResize(paramId, before);
        source_->endGroupedWrite();
    }
    if (!closed_)
        animateRestore(cellsBefore, shapesBefore, imageBefore, /*rebuilt*/ false);
}

void CardLayoutOnCardEditor::repackAfterResize(const juce::String& paramId, juce::Rectangle<int> before) {
    const int cell = indexOfCell(paramId);
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (cell < 0 || body == nullptr ||
        cells_[(size_t)cell].rect.getWidth() == before.getWidth() &&
            cells_[(size_t)cell].rect.getHeight() == before.getHeight())
        return;
    const int section = cells_[(size_t)cell].section;
    if (!body->getPlan().sections[(size_t)section].freeform)
        return;
    std::vector<int> indices = cellsOfSection(section);
    std::vector<juce::Rectangle<int>> rects;
    size_t changed = 0;
    for (size_t k = 0; k < indices.size(); ++k) {
        rects.push_back(cells_[(size_t)indices[k]].rect);
        if (indices[k] == cell)
            changed = k;
    }
    const auto packed = oncard::repackRow(rects, changed, before, limitsFor(*body, section, card_->bodyGeometry()));
    if (packed == rects)
        return;
    CellRects finals;
    for (size_t k = 0; k < indices.size(); ++k) {
        finals.emplace_back(indices[k], packed[k]);
    }
    writeSection(section, finals);
}

// The section's cells, each at its final rect, become free positions in the node's layout; the source
// writes it and rebuilds the card, and this overlay re-syncs to the card that results.
void CardLayoutOnCardEditor::writeSection(int section, const std::vector<std::pair<int, juce::Rectangle<int>>>& rects) {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || source_ == nullptr)
        return;
    std::vector<OnCardCell> placed;
    for (const auto& [index, rect] : rects) {
        placed.push_back(cells_[(size_t)index]);
        placed.back().rect = rect;
    }
    const auto g = card_->bodyGeometry();
    writeLayout(withCellPositions(body->explicitLayout(), placed, collectViews(*card_, section), g.contentX,
                                  body->getPlan().sections[(size_t)section].cellTop));
}

// The source writes `layout` and rebuilds the card; this overlay re-syncs to the card that results.
//
// Every write runs in the card glide's restore Scope, as the right-click quick path and an undo do (the card it
// resizes pushes its neighbours aside, and its jack rows fade), and the controls it moved or resized glide from
// where they were drawn to where the card put them: a resize is never a pop (docs/layout/animation.md,
// "Edit Layout writes glide"). Reduce Motion, Animations Off and a canvas that is not on screen land at once.
void CardLayoutOnCardEditor::writeLayout(const CardLayout& layout, WriteGlide glide) {
    if (source_ == nullptr)
        return;
    const auto cellsBefore = cells_;
    const auto shapesBefore = groupShapes_;
    const auto imageBefore = cardImage_;
    std::optional<CardGlideAnimator::Scope> scope;
    if (auto* graph = graphEditor_.getComponent())
        scope.emplace(graph->getCardGlide(), /*restore=*/true);
    writing_ = true;
    source_->apply(layout, applyToAll_);
    writing_ = false;
    keepHomes_ = true;
    syncToCard();
    keepHomes_ = false;
    scope.reset();
    if (!closed_ && glideHold_ == 0)
        animateRestore(cellsBefore, shapesBefore, imageBefore, glide == WriteGlide::Restore);
}

// From where every cell stood to where it is now: the pushed ones glide aside, the dropped one settles.
// Nothing slides under Reduce Motion or with nothing on screen.
void CardLayoutOnCardEditor::startGlide(std::vector<Move> moves) {
    if (closing_ || closed_ || !canAnimate() || prefersReducedMotion())
        return;
    // A drag preview's neighbours still gliding are taken on from where they are drawn: one glide, no second animator.
    for (const auto& g : std::exchange(previewGlides_, {}))
        if (const int cell = indexOfCell(g.move.key); cell >= 0)
            moves.push_back({g.move.key, cells_[(size_t)cell].rect, g.move.to, kPushMs, false});
    std::erase_if(moves, [this](const Move& m) { return m.from == m.to || !hasMoveTarget(m.key); });
    if (moves.empty())
        return;
    double longest = 0.0;
    for (const auto& m : moves) {
        longest = std::max(longest, m.ms);
        moveKeyTo(m.key, m.from);
    }
    const auto start = juce::Time::getMillisecondCounterHiRes();
    const auto place = [this, moves](float elapsedMs) {
        for (const auto& m : moves)
            if (hasMoveTarget(m.key)) {
                const float t = juce::jlimit(0.0f, 1.0f, elapsedMs / (float)m.ms);
                moveKeyTo(m.key, lerpRect(m.from, m.to, m.easeIn ? easeInCubic(t) : easeOutCubic(t)));
            }
    };
    glideFrame_ = place;
    finishGlide_ = [this, place] {
        glidePump_.stop();
        glideFrame_ = nullptr;
        place(1.0e9f);
        if (proxyReturning_)
            dropHideProxy();
    };
    glidePump_.run(
        longest, [place, start] { place((float)(juce::Time::getMillisecondCounterHiRes() - start)); },
        [this] {
            finishGlide_ = nullptr;
            glideFrame_ = nullptr;
            if (proxyReturning_)
                dropHideProxy();
        });
}

// A stacked group takes a dim when it is one a control can be dropped on.
bool CardLayoutOnCardEditor::sectionTakesDims(int section) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || section < 0 || section >= (int)body->getPlan().sections.size())
        return false;
    const auto& s = body->getPlan().sections[(size_t)section];
    return s.visible && !s.footer && s.tabGroup < 0 && !s.mode && !s.row;
}

// The group whose slot is lit: the one the dragged control would land in; none below the card (the hide area is lit
// then) and none outside a drag.
int CardLayoutOnCardEditor::litSection() const {
    if (!drag_.moving || drag_.hiding || drag_.cell < 0 || drag_.cell >= (int)cells_.size())
        return -1;
    return drag_.target;
}

int CardLayoutOnCardEditor::sectionCount() const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    return body != nullptr ? (int)body->getPlan().sections.size() : 0;
}

int CardLayoutOnCardEditor::getLitSlotCountForTest() const {
    if (!drag_.moving)
        return 0;
    if (drag_.hiding)
        return hideZone_.isActive() ? 1 : 0;
    return slot_.isEmpty() ? 0 : 1;
}

int CardLayoutOnCardEditor::getDimmedSectionCountForTest() const {
    if (dragFade_ <= 0.0f)
        return 0;
    int n = 0;
    for (int i = 0; i < sectionCount(); ++i)
        if (sectionTakesDims(i) && i != litSection())
            ++n;
    return n;
}

int CardLayoutOnCardEditor::getUndimmedSectionCountForTest() const {
    int n = 0;
    for (int i = 0; i < sectionCount(); ++i)
        if (sectionTakesDims(i) && (dragFade_ <= 0.0f || i == litSection()))
            ++n;
    return n;
}

// "Stages, line 2": the group's title (its display name when it has none) and the row the slot is on, counted
// among the group's cells as the drop would leave them. A slot on a row of its own below the others is a new line.
juce::String CardLayoutOnCardEditor::slotNameFor(int section, juce::Rectangle<int> slot) const {
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr || section < 0 || section >= (int)body->getPlan().sections.size())
        return {};
    const auto& s = body->getPlan().sections[(size_t)section];
    CardSection named;
    named.id = s.id;
    named.title = s.title;
    std::vector<juce::Rectangle<int>> rects;
    for (int i : cellsOfSection(section))
        if (i != drag_.cell)
            rects.push_back(placedRect(drag_.placed, i, drag_.baseline[(size_t)i]));
    rects.push_back(slot);
    int line = 1;
    const auto rows = oncard::rowsOf(rects);
    for (int r = 0; r < (int)rows.size(); ++r)
        for (int index : rows[(size_t)r])
            if (index == (int)rects.size() - 1)
                line = r + 1;
    return cardSectionDisplayName(named) + ", line " + juce::String(line);
}

// The slot the drop now plans, and its chip. Called after every preview.
void CardLayoutOnCardEditor::updateDropSlot() {
    const bool laneDrag = drag_.cell >= 0 && drag_.cell < (int)cells_.size() && cells_[(size_t)drag_.cell].lane;
    const bool lit = drag_.moving && !drag_.hiding && !drag_.droppedRect.isEmpty() && !drag_.lane.nudging &&
                     (laneDrag ? drag_.lane.valid : sectionTakesDims(drag_.target));
    const auto slot = lit ? drag_.droppedRect : juce::Rectangle<int>();
    const auto name = !lit ? juce::String() : laneDrag ? drag_.lane.chip : slotNameFor(drag_.target, slot);
    if (slot != slot_ || name != slotName_) {
        slot_ = slot;
        slotName_ = name;
        repaint();
    }
}

// The dim and the slot fade in when a drag begins and out when it ends or is cancelled: each thing returns the way it
// came. Reduce Motion, Animations Off and an editor not on screen land at once.
void CardLayoutOnCardEditor::showDropTarget(bool shown) {
    dragFadePump_.stop();
    const float from = dragFade_;
    const float to = shown ? 1.0f : 0.0f;
    if (!shown) {
        slot_ = {};
        slotName_ = {};
    }
    if (prefersReducedMotion() || animationsOff() || !canAnimate() || from == to) {
        dragFade_ = to;
        repaint();
        return;
    }
    const auto start = juce::Time::getMillisecondCounterHiRes();
    dragFadePump_.run(
        kDropFadeMs,
        [this, from, to, start, shown] {
            const auto t =
                (float)juce::jlimit(0.0, 1.0, (juce::Time::getMillisecondCounterHiRes() - start) / kDropFadeMs);
            dragFade_ = from + (to - from) * (shown ? easeOutCubic(t) : easeInCubic(t));
            repaint();
        },
        [this, to] {
            dragFade_ = to;
            repaint();
        });
}

// The room a group that lost its last control keeps under its title, drawn as a quiet dashed slot with a hint.
std::vector<juce::Rectangle<int>> CardLayoutOnCardEditor::getEmptySlotsForTest() const {
    std::vector<juce::Rectangle<int>> slots;
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return slots;
    const auto g = card_->bodyGeometry();
    for (const auto& s : body->getPlan().sections)
        if (s.visible && s.isEmptyTitled())
            slots.emplace_back(g.contentX, s.cellTop, g.contentW, cardbody::kRowHeight);
    return slots;
}

void CardLayoutOnCardEditor::paintEmptySlots(juce::Graphics& g) const {
    const auto& theme = synth::theme::themeOf(*this);
    const float dashes[] = {4.0f, 3.0f};
    for (const auto& slot : getEmptySlotsForTest()) {
        const auto area = slot.toFloat().reduced(1.0f);
        juce::Path outline, dashed;
        outline.addRoundedRectangle(area, theme.metrics.cornerRadius);
        juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashes, 2);
        g.setColour(theme.colors.textMuted);
        g.fillPath(dashed);
        g.setFont(juce::Font(juce::FontOptions(theme.type.label)));
        g.drawText("Drop a control here", slot, juce::Justification::centred);
    }
}

void CardLayoutOnCardEditor::paintDropTarget(juce::Graphics& g) const {
    if (dragFade_ <= 0.0f)
        return;
    const auto& theme = synth::theme::themeOf(*this);
    const auto* body = card_ != nullptr ? card_->getCardBody() : nullptr;
    if (body == nullptr)
        return;
    const int lit = litSection();
    g.setColour(theme.colors.surface.withAlpha(kDimAlpha * dragFade_));
    for (int i = 0; i < (int)body->getPlan().sections.size(); ++i)
        if (sectionTakesDims(i) && i != lit)
            g.fillRoundedRectangle(sectionArea(i).toFloat().reduced(2.0f), theme.metrics.cornerRadius);
    if (slot_.isEmpty())
        return;
    const auto frame = slot_.toFloat().expanded(kSlotGrow);
    g.setColour(theme.colors.accent.withAlpha(kSlotWash * dragFade_));
    g.fillRoundedRectangle(frame, theme.metrics.cornerRadius);
    juce::Path outline;
    outline.addRoundedRectangle(frame.reduced(0.75f), theme.metrics.cornerRadius);
    juce::Path dashed;
    const float dashes[] = {4.0f, 3.0f};
    juce::PathStrokeType(1.5f).createDashedStroke(dashed, outline, dashes, 2);
    g.setColour(theme.colors.accent.withAlpha(dragFade_));
    g.fillPath(dashed);

    // The chip sits on the slot's top edge, right-aligned, or under it when the card's top is too near.
    const auto font = juce::Font(juce::FontOptions(theme.type.label, juce::Font::bold));
    const float width = juce::GlyphArrangement::getStringWidth(font, slotName_) + 14.0f;
    float y = frame.getY() - kChipHeight - kChipGap;
    if (y < (float)cardArea().getY())
        y = frame.getBottom() + kChipGap;
    // A name wider than the slot (a narrow lane cell) must not run past the card's left edge, where the card clips it.
    const float x = std::max((float)cardArea().getX() + 2.0f, frame.getRight() - width);
    const juce::Rectangle<float> chip(x, y, width, kChipHeight);
    g.setColour(theme.colors.accent.withAlpha(dragFade_));
    g.fillRoundedRectangle(chip, kChipHeight * 0.5f);
    g.setColour(theme.colors.bg0.withAlpha(dragFade_));
    g.setFont(font);
    g.drawText(slotName_, chip, juce::Justification::centred);
}

} // namespace synth::ui
