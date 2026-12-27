// Concern: TimelineTakeLanes' edits of whole lanes: insert, duplicate, delete, rename, solo, keep the composite, the
// drag and the keys that reorder them, and the drag and the keys that resize them. Each is one undo step.
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"

#include "Timeline/TakeComp.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
int indexOfLane(const synth::Track& track, synth::TakeLaneId lane) {
    for (int i = 0; i < (int)track.takeLanes.size(); ++i)
        if (track.takeLanes[(size_t)i].id == lane)
            return i;
    return -1;
}
} // namespace

void TimelineTakeLanes::edit(const std::function<void()>& mutation) {
    if (performEdit)
        performEdit(mutation);
    else
        mutation();
}

bool TimelineTakeLanes::insertLaneBelow(synth::ClipRow row) {
    if (!canHaveLanes(row.track) || refuses(row.track))
        return false;
    const auto& track = *doc_->getTrack(row.track);
    const int index = row.isNewLane() ? -1 : row.isLane() ? indexOfLane(track, row.lane) + 1 : 0;
    setExpanded(row.track, true);
    synth::TakeLaneId made;
    edit([&] { made = doc_->addTakeLane(row.track, {}, index); });
    return made.isValid() && focusLane({row.track, made});
}

bool TimelineTakeLanes::duplicateLane(synth::ClipRow row) {
    if (row.isNewLane() || refuses(row.track))
        return false;
    synth::TakeLaneId made;
    edit([&] { made = doc_->duplicateTakeLane(row.lane); });
    return made.isValid() && focusLane({row.track, made});
}

bool TimelineTakeLanes::removeLane(synth::ClipRow row) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(row.track) : nullptr;
    const int index = track != nullptr ? indexOfLane(*track, row.lane) : -1;
    if (index < 0 || refuses(row.track))
        return false;
    bool changed = false;
    edit([&] { changed = doc_->removeTakeLane(row.lane); });
    if (track = doc_->getTrack(row.track); changed && track != nullptr)
        focusLane(rowsOf(*track)[(size_t)index]);
    return changed;
}

bool TimelineTakeLanes::moveLane(synth::ClipRow row, int delta) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(row.track) : nullptr;
    const int index = track != nullptr ? indexOfLane(*track, row.lane) : -1;
    const int to = index + delta;
    if (index < 0 || !juce::isPositiveAndBelow(to, (int)track->takeLanes.size()) || drag_.isReordering() ||
        refuses(row.track))
        return false;
    bool changed = false;
    edit([&] { changed = doc_->moveTakeLane(row.lane, to); });
    return changed;
}

bool TimelineTakeLanes::renameLane(synth::ClipRow row, const juce::String& name) {
    if (row.isNewLane() || refuses(row.track))
        return false;
    bool changed = false;
    edit([&] { changed = doc_->setTakeLaneName(row.lane, name); });
    return changed;
}

bool TimelineTakeLanes::beginRename(synth::ClipRow row) {
    auto* header = headerFor(row);
    return header != nullptr && !refuses(row.track) && header->beginRename();
}

bool TimelineTakeLanes::toggleSolo(synth::ClipRow row) {
    if (row.isNewLane() || refuses(row.track))
        return false;
    bool changed = false;
    edit([&] { changed = synth::toggleSoloLane(*doc_, row.lane); });
    return changed;
}

bool TimelineTakeLanes::keepComposite(synth::TrackId track) {
    if (laneCount(track) == 0 || refuses(track))
        return false;
    setExpanded(track, false); // the lanes fold as they were; they are forgotten under the fold
    bool changed = false;
    edit([&] { changed = doc_->clearTakeLanes(track); });
    return changed;
}

bool TimelineTakeLanes::stepHeight(synth::TrackId trackId, int direction) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(trackId) : nullptr;
    if (track == nullptr)
        return false;
    const double scale = direction == 0  ? 1.0
                         : direction > 0 ? track->takeLaneHeightScale * kHeightStep
                                         : track->takeLaneHeightScale / kHeightStep;
    bool changed = false;
    edit([&] { changed = doc_->setTakeLaneHeightScale(trackId, scale); });
    relayout();
    return changed;
}

// --------------------------------------------------------------------------------------------------- the height drag
// --

// Previewed here and written once, on release. The dragged edge has `rowsAbove` rows over it that all grow, so each
// takes its share and the edge stays under the pointer.
void TimelineTakeLanes::beginHeightDrag(synth::ClipRow row) {
    const auto* track = doc_ != nullptr ? doc_->getTrack(row.track) : nullptr;
    if (track == nullptr)
        return;
    const int index = row.isNewLane() ? (int)track->takeLanes.size() : indexOfLane(*track, row.lane);
    heightDrag_ = HeightDrag{row.track, std::max(1, index + 1), track->takeLaneHeightScale, track->takeLaneHeightScale};
}

void TimelineTakeLanes::dragHeight(int deltaPx) {
    if (!heightDrag_)
        return;
    heightDrag_->scale =
        std::clamp(heightDrag_->startScale + (double)deltaPx / (double)(heightDrag_->rowsAbove * kRowHeight),
                   synth::Track::kMinTakeLaneHeightScale, synth::Track::kMaxHeightScale);
    relayout();
}

void TimelineTakeLanes::endHeightDrag() {
    if (!heightDrag_)
        return;
    const auto done = *std::exchange(heightDrag_, std::nullopt);
    if (doc_ != nullptr)
        edit([&] { doc_->setTakeLaneHeightScale(done.track, done.scale); });
    relayout();
}

// ---------------------------------------------------------------------------------------------------- the reorder drag
// --

void TimelineTakeLanes::beginDrag(synth::ClipRow row, int screenY) {
    drag_.discard();
    dragLanes_.clear();
    const auto* track = doc_ != nullptr ? doc_->getTrack(row.track) : nullptr;
    const int key = track != nullptr ? indexOfLane(*track, row.lane) : -1;
    if (key < 0 || track->freeze.active())
        return;
    glide_.stop(glideUpdater_);
    glideFrom_.clear();
    dragTrack_ = row.track.value;
    dragPressY_ = screenY;
    std::vector<ReorderDragAnimator::Slot> slots;
    const float height = (float)std::lround(kRowHeight * heightScaleOf(*track));
    for (const auto start : laneStarts(*track))
        slots.push_back({start, height});
    for (const auto& lane : track->takeLanes)
        dragLanes_.push_back(lane.id.value);
    const float pointer = (float)headerParent_.getLocalPoint(nullptr, juce::Point<int>(0, screenY)).y;
    drag_.begin(slots, key, pointer - slots[(size_t)key].start, pointer);
}

// The list follows first (only while really dragging, so Esc stops it), then the pointer is read in the scrolled list.
void TimelineTakeLanes::dragTo(int screenY) {
    if (dragLanes_.empty())
        return;
    float pointer = (float)headerParent_.getLocalPoint(nullptr, juce::Point<int>(0, screenY)).y;
    if (isReorderDragging() && followReorderDrag)
        pointer = followReorderDrag(screenY, dragPressY_);
    if (!drag_.dragTo(pointer))
        return;
    if (followReorderDrag) {
        const float inside = followReorderDrag(screenY, dragPressY_); // just lifted: the row stays inside the view
        if (inside != pointer)
            drag_.dragTo(inside);
    }
    relayout();
}

void TimelineTakeLanes::reaimReorderDrag(int screenY) { dragTo(screenY); }

void TimelineTakeLanes::endDrag() {
    if (reorderDragEnded)
        reorderDragEnded();
    if (dragLanes_.empty() || drag_.end() != ReorderDragSession::End::Commit)
        return;
    const auto& animator = drag_.animator();
    const int from = animator.getDraggedKey(), to = animator.getInsertionIndex();
    const synth::TrackId trackId{dragTrack_};
    if (from != to) {
        committingDrag_ = true; // the drag's own animator carries the lanes home
        edit([&] { doc_->moveTakeLane(synth::TakeLaneId{dragLanes_[(size_t)from]}, to); });
        committingDrag_ = false;
    }
    const auto* track = doc_->getTrack(trackId);
    if (track == nullptr || track->takeLanes.size() != dragLanes_.size()) {
        drag_.discard();
        return;
    }
    // Where each lane of the drag's order ends up.
    const auto starts = laneStarts(*track);
    std::vector<float> finalStarts;
    for (const auto id : dragLanes_)
        finalStarts.push_back(starts[(size_t)std::max(0, indexOfLane(*track, synth::TakeLaneId{id}))]);
    drag_.release(finalStarts);
    relayout();
}

} // namespace synth::ui
