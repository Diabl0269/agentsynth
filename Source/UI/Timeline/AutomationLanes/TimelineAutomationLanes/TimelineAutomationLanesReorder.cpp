// Concern: TimelineAutomationLanes' lane reorder -- dragging a lane header up or down within its track, and Move Lane
// Up/Down from the keyboard. The gesture is the shared ReorderDragSession; only the header column animates (a
// block is a lane row plus its modulator rows), the curve editors follow the new order when the drop commits, like the
// clip lanes follow a track reorder. A lane only ever moves inside its own track.
#include "UI/Timeline/AutomationLanes/AutomationLaneHeader/SelectedValueEntry.h"
#include "UI/Timeline/AutomationLanes/TimelineAutomationLanes/TimelineAutomationLanes.h"

#include "UI/Layout/FocusRegion.h"
#include "UI/Timeline/AutomationLanes/AutomationLaneActions.h"
#include "UI/Timeline/AutomationLanes/PatchSections/PatchSection.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
int indexOfLane(const std::vector<synth::LaneId>& ids, synth::LaneId id) {
    const auto it = std::find(ids.begin(), ids.end(), id);
    return it == ids.end() ? -1 : static_cast<int>(it - ids.begin());
}

} // namespace

// Wires the header's gesture and keys to the pool. The header outlives neither the pool nor the doc, and every callback
// resolves the lane by id when it runs.
void TimelineAutomationLanes::wireHeader(AutomationLaneHeaderComponent& header, synth::LaneId id) {
    header.getValueEntry().begin = [this, id]() -> std::optional<LaneTypedEdit> {
        auto* editor = editorFor(id);
        if (editor == nullptr)
            return std::nullopt;
        return editor->beginTypedEdit(editor->getPointSelection().getSelected());
    };
    header.onDragPress = [this, id](int screenY) { beginLaneDrag(id, screenY); };
    header.onDragMove = [this](int screenY) { dragLane(screenY); };
    header.onDragRelease = [this] { return endLaneDrag(); };
    header.onLaneKey = [this, id](const juce::KeyPress& key) {
        return handleLaneKey(id, key) || handleLaneHeightKey(id, key);
    };
    header.readTabKey = [this](const juce::KeyPress& key) { return focusCycleDirection(key, shortcuts_); };
    header.onFocusMoveRequested = [this, &header](int direction) {
        if (onFocusMoveRequested)
            onFocusMoveRequested(header, direction);
    };
    header.onKeyboardFocused = [this, &header] {
        if (onKeyboardStopFocused)
            onKeyboardStopFocused(header);
    };
    header.laneRangeProvider = [this, id]() -> std::optional<std::pair<double, double>> {
        if (hasLaneRange() && laneRangeIsOnLane(id))
            return std::make_pair(laneRange_.getStartBeat(), laneRange_.getEndBeat());
        // No Range selection here: the stretch of the points selected with the Select tool.
        if (const auto* editor = editorFor(id))
            return editor->pointSelectionSpan();
        return std::nullopt;
    };
    header.onCreateCustomLfo = [this, id](double startBeat, double endBeat) {
        createCustomLfoFromRange(id, startBeat, endBeat);
    };
    // The edit tray's height is part of the lane's block, so the rows below make room as it slides.
    header.getControlStrip().onTrayExtentChanged = [this] {
        if (onLayoutChanged)
            onLayoutChanged();
    };
}

// In track order; a modulator's amount lane has no row.
std::vector<synth::LaneId> TimelineAutomationLanes::shownLanesOf(const synth::Track& track, synth::LaneId of) const {
    std::vector<synth::LaneId> ids;
    for (const auto* lane : displayLanes(track))
        if (!isAmountLane(lane->id) && headers_.count(lane->id) > 0 && sectionOf(lane->id) == sectionOf(of))
            ids.push_back(lane->id);
    return ids;
}

// The static start of each of `ids`' blocks in `track`'s CURRENT lane order, header-list coordinates.
std::vector<float> TimelineAutomationLanes::laneStartsFor(const synth::Track& track,
                                                          const std::vector<synth::LaneId>& ids) const {
    std::map<synth::LaneId, float> startOf;
    const auto origin = rowOrigin_.find(track.id);
    float y = origin != rowOrigin_.end() ? static_cast<float>(origin->second) : 0.0f;
    for (const auto& block : blocksOf(track)) {
        if (block.lane != nullptr)
            startOf[block.lane->id] = y;
        y += static_cast<float>(block.height);
    }
    std::vector<float> starts;
    for (const auto id : ids)
        starts.push_back(startOf[id]);
    return starts;
}

float TimelineAutomationLanes::laneDragPointerY(int screenY) const {
    return static_cast<float>(headerParent_.getLocalPoint(nullptr, juce::Point<int>(0, screenY)).y);
}

// Slots are the blocks' STATIC positions, never their current bounds, so a press during an earlier drop's settle still
// starts from the true layout. The grab offset is taken once, in list coordinates
// (docs/layout/animation.md#reorder-drag).
void TimelineAutomationLanes::beginLaneDrag(synth::LaneId lane, int screenY) {
    dragPressScreenY_ = screenY;
    laneDrag_.discard();
    dragLaneIds_.clear();
    liftedLane_ = {};
    const auto* track = doc_ != nullptr ? doc_->getTrackForLane(lane) : nullptr;
    if (track == nullptr)
        return;
    const auto ids = shownLanesOf(*track, lane);
    const int key = indexOfLane(ids, lane);
    if (key < 0)
        return;
    std::vector<ReorderDragAnimator::Slot> slots;
    const auto starts = laneStartsFor(*track, ids);
    for (size_t i = 0; i < ids.size(); ++i)
        slots.push_back({starts[i], static_cast<float>(laneBlockHeight(*doc_->getLane(ids[i])))});
    dragLaneIds_ = ids;
    dragTrack_ = track->id;
    const float pointer = laneDragPointerY(screenY);
    laneDrag_.begin(slots, key, pointer - slots[static_cast<size_t>(key)].start, pointer);
}

// The list follows first (only while really dragging, so Esc stops it), then the pointer is read in the scrolled list.
void TimelineAutomationLanes::dragLane(int screenY) {
    if (dragLaneIds_.empty())
        return;
    float pointer = laneDragPointerY(screenY);
    if (laneDrag_.animator().isDragging() && followReorderDrag)
        pointer = followReorderDrag(screenY, dragPressScreenY_);
    if (!laneDrag_.dragTo(pointer))
        return;
    if (followReorderDrag) {
        // The drag has just lifted: the follow starts now, and the row is drawn at the pointer kept inside the view.
        const float inside = followReorderDrag(screenY, dragPressScreenY_);
        if (inside != pointer)
            laneDrag_.dragTo(inside);
    }
    liftedLane_ = dragLaneIds_[static_cast<size_t>(laneDrag_.animator().getDraggedKey())];
    onLaneDragFrame();
}

void TimelineAutomationLanes::reaimReorderDrag(int screenY) {
    if (laneDrag_.animator().isDragging())
        dragLane(screenY);
    else if (modDrag_.animator().isDragging())
        dragModulator(screenY);
}

// True when the press never became a drag, i.e. it was a plain click.
bool TimelineAutomationLanes::endLaneDrag() {
    if (reorderDragEnded)
        reorderDragEnded();
    if (dragLaneIds_.empty())
        return true;
    switch (laneDrag_.end()) {
    case ReorderDragSession::End::Click:
        return true;
    case ReorderDragSession::End::Commit:
        commitLaneDrag();
        return false;
    case ReorderDragSession::End::Cancelled:
    case ReorderDragSession::End::Nothing:
        break;
    }
    return false;
}

// The drop is ONE moveLaneOrderUndoable to the doc index of the visible lane whose slot the block landed in (hidden
// amount lanes share the list, so the animator's slot index is not a doc index). The doc notification re-places the
// headers synchronously, and the pooled headers survive it, so release() right after glides each block from where it
// was dropped to its final slot.
void TimelineAutomationLanes::commitLaneDrag() {
    const auto& animator = laneDrag_.animator();
    const int dragged = animator.getDraggedKey();
    const int insertion = animator.getInsertionIndex();
    const auto lane = dragLaneIds_[static_cast<size_t>(dragged)];
    const auto* track = doc_ != nullptr ? doc_->getTrack(dragTrack_) : nullptr;
    if (track != nullptr && insertion != dragged) {
        const auto target = dragLaneIds_[static_cast<size_t>(insertion)];
        int docIndex = -1;
        for (int i = 0; i < (int)track->lanes.size(); ++i)
            if (track->lanes[(size_t)i].id == target)
                docIndex = i;
        if (docIndex >= 0)
            moveLaneOrderUndoable(*doc_, undo_, lane, docIndex);
    }
    track = doc_ != nullptr ? doc_->getTrack(dragTrack_) : nullptr;
    if (track == nullptr) {
        laneDrag_.discard();
        return;
    }
    laneDrag_.release(laneStartsFor(*track, dragLaneIds_));
    onLaneDragFrame();
}

// An undo or redo that only changed the order of a track's lanes (called right after the pools synced, before the panel
// lays the headers out again): the blocks start where they stood and release() glides each to its restored slot on the
// same animator a drop settles on, nothing lifted. Mirrors the track rows' undo glide (glideTrackRowsFrom).
void TimelineAutomationLanes::glideLanesReorderedByRestore(
    const std::map<synth::TrackId, std::vector<synth::LaneId>>& before) {
    laneDrag_.animator().finishIfSettled(); // a settle whose frames never came (off screen) is over
    if (laneDrag_.isReordering() || !canAnimateBlocks())
        return; // a real drag owns the animator
    for (const auto& [trackId, ids] : before) {
        const auto now = shownBlocks_.find(trackId);
        const auto* track = doc_->getTrack(trackId);
        if (now == shownBlocks_.end() || track == nullptr || now->second == ids || ids.size() < 2 ||
            !std::is_permutation(ids.begin(), ids.end(), now->second.begin(), now->second.end()))
            continue;
        std::vector<ReorderDragAnimator::Slot> slots;
        for (const auto id : ids) {
            const auto* header = headerFor(id);
            const auto height = placedBlockHeights_.find(id);
            if (header == nullptr || height == placedBlockHeights_.end())
                return;
            slots.push_back({static_cast<float>(header->getY()), static_cast<float>(height->second)});
        }
        dragLaneIds_ = ids;
        dragTrack_ = trackId;
        liftedLane_ = {};
        laneDrag_.discard();
        auto& animator = laneDrag_.animator();
        animator.begin(slots, 0, 0.0f, slots[0].start - 2.0f * ReorderDragAnimator::kDragThresholdPx, true);
        animator.dragTo(slots[0].start); // lifts nothing visible: the first block has not moved
        laneDrag_.release(laneStartsFor(*track, ids));
        return;
    }
}

void TimelineAutomationLanes::stepLaneGlideForTest() {
    laneDrag_.animator().finishIfSettled();
    onLaneDragFrame();
}

void TimelineAutomationLanes::discardLaneDrag() {
    laneDrag_.discard();
    dragLaneIds_.clear();
    liftedLane_ = {};
}

// Re-places the dragged track's headers from the animator; runs per drag event, per frame of a tween and once after
// Esc.
void TimelineAutomationLanes::onLaneDragFrame() {
    if (!laneDrag_.isReordering())
        liftedLane_ = {};
    const auto origin = rowOrigin_.find(dragTrack_);
    if (origin != rowOrigin_.end())
        placeHeadersFor(dragTrack_, origin->second, {rowLeft_[dragTrack_], rowWidth_});
    headerParent_.repaint();
}

// Alt+Up / Down (rebindable: timelineMoveLaneUp / timelineMoveLaneDown), offered by the focused header's controls
// and the focused editor.
bool TimelineAutomationLanes::handleLaneKey(synth::LaneId lane, const juce::KeyPress& key) {
    const int direction = laneMoveDirection(key);
    if (direction == 0)
        return false;
    moveLaneBy(lane, direction);
    return true; // consumed even at an end, so the combo or the point nudge never sees an Alt+arrow
}

bool TimelineAutomationLanes::moveLaneBy(synth::LaneId lane, int delta) {
    const auto* track = doc_ != nullptr ? doc_->getTrackForLane(lane) : nullptr;
    auto* header = headerFor(lane);
    if (track == nullptr || header == nullptr || laneDrag_.isReordering())
        return false;
    const auto ids = shownLanesOf(*track, lane);
    const int from = indexOfLane(ids, lane);
    const int to = from + delta;
    if (from < 0 || to < 0 || to >= (int)ids.size())
        return false;
    int docIndex = -1;
    for (int i = 0; i < (int)track->lanes.size(); ++i)
        if (track->lanes[(size_t)i].id == ids[(size_t)to])
            docIndex = i;
    const auto trackId = track->id;
    const float fromY = static_cast<float>(header->getY());
    if (docIndex < 0 || !moveLaneOrderUndoable(*doc_, undo_, lane, docIndex))
        return false;

    // The doc notification re-placed everything at its final slot; the moved block glides in from where it stood.
    const auto* moved = doc_->getTrack(trackId);
    if (moved == nullptr)
        return true;
    const auto order = shownLanesOf(*moved, lane);
    const int key = indexOfLane(order, lane);
    if (key < 0)
        return true;
    std::vector<ReorderDragAnimator::Slot> slots;
    const auto starts = laneStartsFor(*moved, order);
    for (size_t i = 0; i < order.size(); ++i)
        slots.push_back({starts[i], static_cast<float>(laneBlockHeight(*doc_->getLane(order[i])))});
    dragLaneIds_ = order;
    dragTrack_ = trackId;
    liftedLane_ = lane;
    laneDrag_.settleInto(slots, key, fromY);
    onLaneDragFrame();
    return true;
}

} // namespace synth::ui
