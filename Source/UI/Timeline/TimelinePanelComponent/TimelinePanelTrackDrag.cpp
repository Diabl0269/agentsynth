// Concern: TimelinePanelComponent's drag-to-reorder of the track header rows -- the
// animator glue, autoscroll, the drop's doc move, and row placement while a reorder is in flight.
// The row (TimelineTrackHeaderComponent) detects the gesture and hands up raw screen Y; the clip
// lanes on the right are NOT animated, they follow the new order when the drop commits.
#include "AppUndoManager.h"
#include "Timeline/TrackFolders.h"
#include "TimelinePanelComponent.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/ReorderDrag/ViewportDragScroll.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TrackFolderFold.h"
#include <algorithm>
#include <cmath>
#include <utility>

namespace synth::ui {

namespace {
constexpr float kRowRadius = 3.0f;

int indexOfTrack(const std::vector<synth::TrackId>& ids, synth::TrackId id) {
    const auto it = std::find(ids.begin(), ids.end(), id);
    return it == ids.end() ? -1 : static_cast<int>(it - ids.begin());
}

// The track order after dropping `selected` as one block (their current relative order) where the dragged row lands:
// among the tracks that are not selected, the block sits where the dragged row would sit with them alone.
// `insertion` is the dragged row's final index in `order`.
std::vector<synth::TrackId> blockDropOrder(const std::vector<synth::TrackId>& order,
                                           const std::vector<synth::TrackId>& selected, int dragged, int insertion) {
    const auto isSelected = [&selected](synth::TrackId id) {
        return std::find(selected.begin(), selected.end(), id) != selected.end();
    };
    std::vector<synth::TrackId> rest; // without the dragged row, where `insertion` is an index
    for (int i = 0; i < static_cast<int>(order.size()); ++i)
        if (i != dragged)
            rest.push_back(order[static_cast<size_t>(i)]);
    int unselectedBefore = 0;
    for (int i = 0; i < std::min(insertion, static_cast<int>(rest.size())); ++i)
        if (!isSelected(rest[static_cast<size_t>(i)]))
            ++unselectedBefore;
    std::vector<synth::TrackId> unselected;
    for (const auto id : order)
        if (!isSelected(id))
            unselected.push_back(id);
    std::vector<synth::TrackId> result(unselected.begin(), unselected.begin() + unselectedBefore);
    for (const auto id : order)
        if (isSelected(id))
            result.push_back(id);
    result.insert(result.end(), unselected.begin() + unselectedBefore, unselected.end());
    return result;
}

// Every track, in the order of the rows on screen: a folder row is followed by the tracks that are no rows of their own
// (folded away, or carried along with it), in their old order.
std::vector<synth::TrackId> widenToAllTracks(const synth::TimelineDoc& doc, const std::vector<synth::TrackId>& shown) {
    std::vector<synth::TrackId> all;
    for (const auto id : shown) {
        all.push_back(id);
        const auto* track = doc.getTrack(id);
        if (track == nullptr || track->kind != synth::TrackKind::Folder)
            continue;
        for (const auto& member : doc.getTracks())
            if (member.folder == id && indexOfTrack(shown, member.id) < 0)
                all.push_back(member.id);
    }
    return all;
}
} // namespace

// Screen Y in the header list's own coordinates. Converted on every event, so the grab offset
// captured at press stays valid while rows move under the pointer and while the viewport scrolls;
// JUCE's getMouseDownPosition() would not (see docs/layout/animation.md#reorder-drag).
float TimelinePanelComponent::trackPointerY(int screenY) const {
    return static_cast<float>(trackHeaderList_.getLocalPoint(nullptr, juce::Point<int>(0, screenY)).y);
}

// Slots are the rows' static positions (their TimelineRowLayout spans), not their current bounds, so a
// press during an earlier drop's settle still starts from the true layout.
void TimelinePanelComponent::beginTrackDrag(synth::TrackId trackId, int screenY) {
    trackPressScreenY_ = screenY;
    trackFrames_.stop();
    trackCancelKey_.disarm();
    trackDragCancelled_ = false;
    trackReorder_.cancel();
    liftedTrackId_ = {};
    reorderTrackIds_.clear();
    const auto layout = rowLayout();
    std::vector<ReorderDragAnimator::Slot> slots;
    int pressedKey = -1;
    // The "Unassigned automation" section is pinned last: it is never a slot, so it can neither be
    // dragged nor have another track dropped below it.
    // A pressed folder row carries its tracks: they are no slots of their own, and the folder's slot is its whole
    // block.
    const auto* pressed = doc_ != nullptr ? doc_->getTrack(trackId) : nullptr;
    const bool carriesMembers = pressed != nullptr && pressed->kind == synth::TrackKind::Folder;
    for (int i = 0; i < trackHeaderList_.headers.size(); ++i) {
        const auto* header = trackHeaderList_.headers.getUnchecked(i);
        if (header->isSectionHeader() || isRowHiddenInFolder(i))
            continue;
        const auto id = header->getTrackId();
        if (carriesMembers && id != trackId && doc_->getTrack(id)->folder == trackId)
            continue;
        if (id == trackId)
            pressedKey = (int)reorderTrackIds_.size();
        reorderTrackIds_.push_back(id);
        auto span = layout.trackSpan(i);
        if (carriesMembers && id == trackId) {
            int last = i; // the block runs down to the folder's last member
            while (last + 1 < trackHeaderList_.headers.size() && doc_->getTracks()[(size_t)last + 1].folder == trackId)
                ++last;
            span = juce::Range<int>(span.getStart(), layout.trackSpan(last).getEnd());
        }
        slots.push_back({static_cast<float>(span.getStart()), static_cast<float>(span.getLength())});
    }
    if (pressedKey < 0)
        return;
    const float pointer = trackPointerY(screenY);
    trackReorder_.begin(slots, pressedKey, pointer - slots[static_cast<size_t>(pressedKey)].start, pointer,
                        isShowing());
    lastDraggedTrackStart_ = slots[static_cast<size_t>(pressedKey)].start;
}

// Feeds the pointer to the shared edge follow of the track list (UI/Layout/ReorderDrag/ViewportDragScroll.h): a pointer
// held in the edge zone of the viewport scrolls it on the display clock, once it moved toward that edge. Every reorder
// in the list uses it: track rows here, lane headers and modulator rows through
// TimelineAutomationLanes::followReorderDrag (they pass their press). A frame scrolls through
// scrollTrackRows so the clip lanes and the viewport stay in step, then re-aims whichever reorder is lifted at the
// resting pointer.
//
// Returns the pointer in the list's coordinates, kept inside the view once the row is lifted: a real pointer can leave
// the window mid-drag, and the row is drawn at the edge it left by while the speed reads the real pointer.
float TimelinePanelComponent::followTrackPointer(int screenY, bool dragging, int pressScreenY) {
    trackFollowScreenY_ = screenY;
    trackFollower_->track(trackHeaderList_, {0, screenY}, viewport_drag_scroll::Axis::Vertical, dragging,
                          juce::Point<int>(0, pressScreenY));
    return trackFollower_->locate();
}

// The animator moved (a drag event, or a scroll frame under a resting pointer): follow it with the rows.
void TimelinePanelComponent::replaceDraggedTrackRows() {
    liftedTrackId_ = reorderTrackIds_[static_cast<size_t>(trackReorder_.getDraggedKey())];
    const bool tweensChanged = trackReorder_.getTweenGeneration() != trackGenerationSeen_;
    startTrackFramesIfNeeded();
    const float start = trackReorder_.getDraggedStart();
    if (tweensChanged || start != lastDraggedTrackStart_) {
        lastDraggedTrackStart_ = start;
        placeTrackHeaders();
        trackHeaderList_.repaint();
    }
}

void TimelinePanelComponent::updateTrackDrag(int screenY) {
    if (!trackReorder_.isPressed() && !trackReorder_.isDragging())
        return;
    const float pointer = followTrackPointer(screenY, trackReorder_.isDragging(), trackPressScreenY_);
    if (!trackReorder_.dragTo(pointer))
        return;
    if (!trackCancelKey_.isArmed())
        trackCancelKey_.arm(*this, [this] { cancelTrackDrag(); });
    trackFollower_->lifted();
    trackReorder_.dragTo(trackFollower_->locate()); // just lifted: from here the row stays inside the view
    replaceDraggedTrackRows();
}

// A frame pump runs only while a tween is in flight; a held drag with the pointer at rest, and a
// settled list, cost no frames and no repaints.
void TimelinePanelComponent::startTrackFramesIfNeeded() {
    if (trackReorder_.getTweenGeneration() == trackGenerationSeen_)
        return;
    trackGenerationSeen_ = trackReorder_.getTweenGeneration();
    if (trackReorder_.needsFrames())
        trackFrames_.run(ReorderDragAnimator::kMakeRoomMs + 20.0, [this] { onTrackReorderFrame(); });
}

void TimelinePanelComponent::onTrackReorderFrame() {
    trackReorder_.finishIfSettled();
    if (!trackReorder_.isReordering())
        liftedTrackId_ = {};
    placeTrackHeaders();
    trackHeaderList_.repaint();
}

// The drop is one TimelineDoc::moveTrack (through the host's undo path, as before) to the animator's
// insertion index, which is already the track's final index. The doc notification rebuilds the
// header column synchronously -- destroying the row whose mouseUp is on the stack (see the ORDERING
// HAZARD note on onRowDragEnded) -- so nothing here touches a row pointer across that call, and
// `committingTrackDrag_` keeps that rebuild from discarding the very gesture being committed.
void TimelinePanelComponent::commitTrackDrag() {
    committingTrackDrag_ = true;
    const int dragged = trackReorder_.getDraggedKey();
    const int insertion = trackReorder_.getInsertionIndex();
    const auto trackId = reorderTrackIds_[static_cast<size_t>(dragged)];

    // Dragging one of several selected tracks moves the whole selection as a block (still one step).
    const auto selected = isTrackSelected(trackId) ? selectedTracks() : std::vector<synth::TrackId>{};
    const auto blockOrder = selected.size() > 1 ? blockDropOrder(reorderTrackIds_, selected, dragged, insertion)
                                                : std::vector<synth::TrackId>{};
    const bool blockMoves = !blockOrder.empty() && blockOrder != reorderTrackIds_;
    if ((blockMoves || (blockOrder.empty() && insertion != dragged)) && doc_ != nullptr) {
        // The new order of the rows on screen, widened to every track (a folder's folded-away or carried tracks follow
        // its row). The dragged tracks forget their folder unless its row travels with them; where they land decides
        // the folder they join (TimelineDoc::setTrackOrder). Same no-host fallback TimelineTrackHeaderComponent::
        // performEdit uses: a panel driven directly against a doc still works.
        auto visibleOrder = blockOrder;
        if (visibleOrder.empty()) {
            visibleOrder = reorderTrackIds_;
            visibleOrder.erase(visibleOrder.begin() + dragged);
            visibleOrder.insert(visibleOrder.begin() + std::min(insertion, (int)visibleOrder.size()), trackId);
        }
        auto fullOrder = widenToAllTracks(*doc_, visibleOrder);
        const auto moved = blockOrder.empty() ? std::vector<synth::TrackId>{trackId} : selected;
        auto mutate = [this, fullOrder, moved] { doc_->setTrackOrder(fullOrder, moved); };
        if (trackHeaderHost_ != nullptr)
            trackHeaderHost_->performTrackEdit(mutate);
        else
            mutate();
    }

    std::vector<float> finalStarts;
    const auto layout = rowLayout();
    for (auto id : reorderTrackIds_) {
        int index = -1;
        for (int i = 0; i < trackHeaderList_.headers.size(); ++i)
            if (trackHeaderList_.headers.getUnchecked(i)->getTrackId() == id)
                index = i;
        if (index < 0) { // the track vanished under the drop
            trackReorder_.cancel();
            break;
        }
        finalStarts.push_back(static_cast<float>(layout.trackTop(index)));
    }
    if (finalStarts.size() == reorderTrackIds_.size())
        trackReorder_.release(finalStarts);
    committingTrackDrag_ = false;

    if (!trackReorder_.isReordering())
        liftedTrackId_ = {};
    startTrackFramesIfNeeded();
    placeTrackHeaders();
    trackHeaderList_.repaint();
}

void TimelinePanelComponent::endTrackDrag() {
    trackFollower_->stop();
    pendingClickCollapse_ = {}; // it was a drag, not a click
    trackCancelKey_.disarm();
    if (trackDragCancelled_) {
        trackDragCancelled_ = false;
        return;
    }
    if (trackReorder_.isPressed()) {
        trackReorder_.cancel();
        return;
    }
    if (!trackReorder_.isDragging())
        return;
    commitTrackDrag();
}

// Esc: nothing is committed -- no track moves, no undo step. The animator glues everything back.
void TimelinePanelComponent::cancelTrackDrag() {
    trackFollower_->stop();
    trackCancelKey_.disarm();
    if (!trackReorder_.isDragging())
        return;
    trackDragCancelled_ = true;
    trackReorder_.abort();
    startTrackFramesIfNeeded();
    onTrackReorderFrame();
}

// An undo/redo that only reordered the tracks: where each row stands right now, in the old order, so the rebuilt
// rows can glide to their new places the way the drop glided them forward. Empty for any other rebuild.
std::vector<TimelinePanelComponent::GlideRow> TimelinePanelComponent::rowsToGlideAfterUndo() const {
    std::vector<GlideRow> rows;
    if (doc_ == nullptr || undoManager_ == nullptr || !undoManager_->isRestoring() || !canAnimateTrackGlide() ||
        synth::ui::prefersReducedMotion())
        return rows;
    const auto& tracks = doc_->getTracks();
    if (static_cast<int>(tracks.size()) != trackHeaderList_.headers.size())
        return rows;
    for (const auto* header : trackHeaderList_.headers) {
        if (header->isSectionHeader() || header->getHeight() <= 0)
            continue; // the Unassigned section is pinned, and a folded-away row has nothing to glide
        const bool known = std::any_of(tracks.begin(), tracks.end(),
                                       [header](const synth::Track& t) { return t.id == header->getTrackId(); });
        if (!known)
            return {};
        rows.push_back(
            {header->getTrackId(), static_cast<float>(header->getY()), static_cast<float>(header->getHeight())});
    }
    return rows;
}

// Same shared ReorderDragAnimator the drop uses: the rows start at their old slots and release() glides each one
// to the slot the rebuilt list put it in (frames run only while a tween is in flight). No row is lifted.
void TimelinePanelComponent::glideTrackRowsFrom(const std::vector<GlideRow>& old) {
    if (old.size() < 2)
        return;
    const auto layout = rowLayout();
    std::vector<ReorderDragAnimator::Slot> slots;
    std::vector<float> finalStarts;
    std::vector<synth::TrackId> ids;
    for (const auto& row : old) {
        int index = -1;
        for (int i = 0; i < trackHeaderList_.headers.size(); ++i)
            if (trackHeaderList_.headers.getUnchecked(i)->getTrackId() == row.id)
                index = i;
        if (index < 0)
            return;
        ids.push_back(row.id);
        slots.push_back({row.y, row.height});
        finalStarts.push_back(static_cast<float>(layout.trackTop(index)));
    }
    bool moved = false;
    for (size_t i = 0; i < slots.size(); ++i)
        moved = moved || slots[i].start != finalStarts[i];
    if (!moved)
        return;

    trackFrames_.stop();
    trackReorder_.begin(slots, 0, 0.0f, slots[0].start - 2.0f * ReorderDragAnimator::kDragThresholdPx,
                        canAnimateTrackGlide());
    trackReorder_.dragTo(slots[0].start); // lifts nothing visible: the dragged row has not moved
    reorderTrackIds_ = ids;
    liftedTrackId_ = {};
    trackReorder_.release(finalStarts);
    trackGenerationSeen_ = 0;
    startTrackFramesIfNeeded();
    placeTrackHeaders();
    trackHeaderList_.repaint();
}

// A rebuild is about to destroy the rows a held drag belongs to.
void TimelinePanelComponent::discardTrackDrag() {
    trackFollower_->stop();
    trackCancelKey_.disarm();
    trackFrames_.stop();
    trackReorder_.cancel();
    liftedTrackId_ = {};
    trackDragCancelled_ = false;
}

// Rows take their y from the animator while a reorder is in flight (the dragged one from its lifted
// position); everything else sits at its static slot. Rows are matched to animator keys by track
// id, so this stays right across the rebuild a drop causes.
void TimelinePanelComponent::placeTrackHeaders() {
    const auto layout = rowLayout();
    const int width = std::max(0, trackHeaderViewport_.getMaximumVisibleWidth());
    const bool reordering = trackReorder_.isReordering();
    for (int i = 0; i < trackHeaderList_.headers.size(); ++i) {
        auto* header = trackHeaderList_.headers.getUnchecked(i);
        int y = layout.trackTop(i);
        float lift = 0.0f;
        const int key = reordering ? indexOfTrack(reorderTrackIds_, header->getTrackId()) : -1;
        if (key >= 0) {
            const bool isDragged = key == trackReorder_.getDraggedKey();
            y = static_cast<int>(
                std::lround(isDragged ? trackReorder_.getDraggedStart() : trackReorder_.getLayoutStart(key)));
            lift = isDragged ? trackReorder_.getLift() : 0.0f;
        }
        const auto* track = doc_ != nullptr ? doc_->getTrack(header->getTrackId()) : nullptr;
        if (key < 0 && reordering && track != nullptr && track->folder.isValid()) {
            // A track carried by a dragged folder keeps its place in the block under the folder row.
            if (const int folderKey = indexOfTrack(reorderTrackIds_, track->folder); folderKey >= 0) {
                const float folderY = folderKey == trackReorder_.getDraggedKey()
                                          ? trackReorder_.getDraggedStart()
                                          : trackReorder_.getLayoutStart(folderKey);
                y = static_cast<int>(std::lround(folderY)) + layout.trackTop(i) -
                    layout.trackTop(trackIndexOf(track->folder));
            }
        }
        const int rowHeight = layout.trackRowHeight(i);
        // A folded-away row has no height and no presence; one mid-fold fades with the folder's openness.
        header->setVisible(rowHeight > 0);
        header->setAlpha(track != nullptr && track->folder.isValid() ? foldState().openness(track->folder) : 1.0f);
        header->setBounds(0, y, width, rowHeight);
        takeLanes().placeHeadersFor(header->getTrackId(), y + rowHeight, width, rowHeight > 0, header->getAlpha());
        automationLanes_.placeHeadersFor(header->getTrackId(),
                                         y + rowHeight + takeLanes().blockHeight(header->getTrackId()), width);
        header->setLift(lift);
        if (lift > 0.0f)
            header->toFront(false);
    }
    placeLaneSeamHandles(layout);
}

// The gap a lifted row leaves is that row's own clip-row height, which a per-track height can change.
int TimelinePanelComponent::liftedTrackRowHeight() const {
    const auto layout = rowLayout();
    if (doc_ != nullptr) {
        const auto& tracks = doc_->getTracks();
        for (int i = 0; i < (int)tracks.size(); ++i)
            if (tracks[(size_t)i].id == liftedTrackId_)
                return layout.trackRowHeight(i);
    }
    return layout.trackRowHeight();
}

// Drawn under the rows (each row fills its own bounds, and the gap is exactly where none stands):
// the dashed marker of the slot the dragged row will land in.
void TimelinePanelComponent::TrackHeaderList::paint(juce::Graphics& g) {
    const auto& reorder = owner_.trackReorder_;
    if (!reorder.isReordering() || !owner_.liftedTrackId_.isValid())
        return;
    const auto* laf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    const int key = indexOfTrack(owner_.reorderTrackIds_, owner_.liftedTrackId_);
    if (laf == nullptr || key < 0)
        return;

    const juce::Rectangle<float> gap(0.0f, reorder.getLayoutStart(key), static_cast<float>(getWidth()),
                                     static_cast<float>(owner_.liftedTrackRowHeight()));
    juce::Path outline;
    outline.addRoundedRectangle(gap.reduced(0.5f), kRowRadius);
    juce::Path dashed;
    const float dashLengths[] = {3.0f, 2.0f};
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashLengths, 2);
    g.setColour(laf->getTheme().colors.border);
    g.fillPath(dashed);
}

} // namespace synth::ui
