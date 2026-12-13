// CardLayoutOnCardEditorLaneNudge.cpp -- a lane control placed freely on its card: by Shift+drag (live under the
// pointer) or by Shift+Alt+arrows (written once the keys settle). It may overlap its neighbours, stays inside the
// card below the title and jacks (clampFreeNudge), and is stored as ONE write of its offset from its slot.
// docs/layout/module-card-layout.md#lane-presentation.
#include "CardLayoutOnCardEditor.h"
#include "OnCardLaneMove.h"
#include "UI/Graph/CardBody/CardBody.h"
#include "UI/Graph/CardBody/CardBodyGeometry.h"
#include "UI/Graph/CardBody/CardBodyLaneView.h"
#include "UI/Graph/ModuleComponent/ModuleComponent.h"
#include <cstdlib>
#include <utility>

namespace synth::ui {

namespace {

constexpr int kBigStep = 4; // a key of a batch moves this much once the batch has taken kFineKeys presses
constexpr int kFineKeys = 3;

// "3 px right, 1 px up", or "" for no offset.
juce::String sentenceOf(juce::Point<int> nudge) {
    juce::StringArray parts;
    if (nudge.x != 0)
        parts.add(juce::String(std::abs(nudge.x)) + " px " + (nudge.x > 0 ? "right" : "left"));
    if (nudge.y != 0)
        parts.add(juce::String(std::abs(nudge.y)) + " px " + (nudge.y > 0 ? "down" : "up"));
    return parts.joinIntoString(", ");
}

} // namespace

std::optional<CardLayoutOnCardEditor::LaneFreeSpot>
CardLayoutOnCardEditor::laneFreeSpotOf(const juce::String& key) const {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    const int index = indexOfCell(key);
    const auto view = laneViewNow();
    const auto* cell = laneCellFor(view, key);
    if (body == nullptr || index < 0 || cell == nullptr)
        return std::nullopt;
    const int gridTop = body->getPlan().sections[(size_t)cells_[(size_t)index].section].cellTop - view.titleBand;
    LaneFreeSpot spot;
    spot.packed = cell->packed.translated(0, gridTop);
    spot.area = surface()->freePlaceArea();
    spot.shown =
        cardbody::clampFreeNudge(spot.packed, spot.area, cell->rect.getPosition() - cell->packed.getPosition());
    return spot;
}

// The pointer carries the offset it began with by how far it has moved, so the control stays under the pointer until
// it reaches the card's edge; no slot changes and no neighbour moves.
void CardLayoutOnCardEditor::dragLaneNudge(juce::Point<int> pointer) {
    const auto spot = laneFreeSpotOf(cells_[(size_t)drag_.cell].key);
    if (!spot)
        return;
    const auto want = drag_.lane.startNudge + (pointer - drag_.pressPoint);
    drag_.lane.nudge = cardbody::clampFreeNudge(spot->packed, spot->area, want);
    liftedParts_.raise(cells_[(size_t)drag_.cell].parts());
    const auto moved = drag_.lane.nudge - drag_.lane.startNudge;
    moveCellTo(drag_.cell, drag_.baseline[(size_t)drag_.cell].translated(moved.x, moved.y));
    repaint();
}

// The release: the offset is stored (or, at zero, cleared) as one write; nothing changed writes nothing.
void CardLayoutOnCardEditor::commitLaneNudge(int cell, juce::Rectangle<int> start, juce::Point<int> nudge,
                                             bool announceIt) {
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    if (body == nullptr || cell < 0 || cell >= (int)cells_.size() || closed_)
        return;
    const auto key = cells_[(size_t)cell].key;
    const auto caption = cells_[(size_t)cell].caption;
    const auto layout =
        nudgeLaneItem(source_->currentLayout(), body->getPlan(), key, cells_[(size_t)cell].section, nudge);
    if (!layout) {
        liftedParts_.restore();
        moveCellTo(cell, start);
        return;
    }
    writeLayout(*layout);
    if (announceIt) {
        const auto sentence = sentenceOf(nudge);
        announce(sentence.isEmpty() ? caption + " back at its slot" : caption + " moved " + sentence);
    }
}

// A key moves the control at once, under the key; the write waits for the keys to stop. The first keys of a batch are
// 1 px each, then each is kBigStep once the batch is a held arrow.
void CardLayoutOnCardEditor::nudgeLaneByKey(const juce::String& key, int dx, int dy) {
    if (laneNudge_.key != key) {
        flushNudge();
        const auto spot = laneFreeSpotOf(key);
        if (!spot)
            return;
        laneNudge_ = {key, cells_[(size_t)indexOfCell(key)].rect, spot->shown, spot->shown, 0};
    }
    const auto spot = laneFreeSpotOf(key);
    if (!spot)
        return;
    const int index = indexOfCell(key);
    const int step = ++laneNudge_.presses > kFineKeys ? kBigStep : 1;
    const auto next =
        cardbody::clampFreeNudge(spot->packed, spot->area, laneNudge_.nudge + juce::Point<int>(dx * step, dy * step));
    startTimer(kNudgeSettleMs);
    if (next == laneNudge_.nudge) {
        announce(cells_[(size_t)index].caption + " is at the card's edge");
        return;
    }
    laneNudge_.nudge = next;
    liftedParts_.raise(cells_[(size_t)index].parts());
    const auto moved = next - laneNudge_.startNudge;
    moveCellTo(index, laneNudge_.startRect.translated(moved.x, moved.y));
    const auto sentence = sentenceOf(next);
    announce(cells_[(size_t)index].caption + (sentence.isEmpty() ? " back at its slot" : " moved " + sentence));
}

void CardLayoutOnCardEditor::flushLaneNudge() {
    if (laneNudge_.key.isEmpty())
        return;
    const auto pending = std::exchange(laneNudge_, {});
    if (const int cell = indexOfCell(pending.key); cell >= 0)
        commitLaneNudge(cell, pending.startRect, pending.nudge, false);
}

// Shift+Alt+0: the control back at its packed place, as one write.
void CardLayoutOnCardEditor::resetLaneNudgeOf(const juce::String& key) {
    flushNudge();
    const auto* body = card_ != nullptr ? surface()->getCardBody() : nullptr;
    const int cell = indexOfCell(key);
    if (body == nullptr || cell < 0 || closed_)
        return;
    const auto caption = cells_[(size_t)cell].caption;
    const auto layout = resetLaneNudge(source_->currentLayout(), body->getPlan(), key, cells_[(size_t)cell].section);
    if (!layout) {
        announce(caption + " is already at its slot");
        return;
    }
    writeLayout(*layout);
    announce(caption + " back at its slot");
}

// A freely placed control may lie over another one, whose outline would then take the mouse: its own goes on top, so
// it can always be picked up again.
void CardLayoutOnCardEditor::raisePlacedOutlines() {
    const auto view = laneViewNow();
    for (const auto& cell : cells_) {
        const auto* lane = laneCellFor(view, cell.key);
        if (lane == nullptr || lane->rect == lane->packed)
            continue;
        if (auto* outline = getOutlineForTest(cell.key))
            outline->toFront(false);
    }
}

} // namespace synth::ui
