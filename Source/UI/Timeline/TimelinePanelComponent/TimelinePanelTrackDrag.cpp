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
#include "UI/Timeline/TrackDropPreview.h"
#include "UI/Timeline/TrackFolderFold.h"
#include "UI/Timeline/TrackFolderIndent.h"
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

// One line per folder down the left of its block, in the space the rows and their lanes leave there.
void paintFolderGuides(juce::Graphics& g, const juce::OwnedArray<TimelineTrackHeaderComponent>& headers,
                       const TimelineRowLayout& layout, int width) {
    const auto step = folderIndentStep(width);
    for (int i = 0; i < headers.size(); ++i) {
        const auto row = headers.getUnchecked(i)->getBounds();
        for (int level = 0; row.getHeight() > 0 && level < kMaxIndentedFolderDepth; ++level)
            if (const auto x = juce::roundToInt(step * ((float)level + 0.5f)); x < row.getX())
                g.fillRect(x, row.getY(), 1, layout.trackSpan(i).getLength());
    }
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
//
// The drag carries the pressed row, or with it the whole selection it is part of, and a folder row carries every row
// inside it: those are no slots of their own, and the folder's slot is its whole block. A press on a row inside a
// selected folder holds that folder.
void TimelinePanelComponent::beginTrackDrag(synth::TrackId trackId, int screenY) {
    trackPressScreenY_ = screenY;
    trackFrames_.stop();
    trackCancelKey_.disarm();
    trackDragCancelled_ = false;
    trackReorder_.cancel();
    liftedTrackId_ = {};
    reorderTrackIds_.clear();
    if (doc_ == nullptr)
        return;
    const auto layout = rowLayout();
    TrackDrag drag;
    drag.rows = synth::trackRowsOf(doc_->getTracks());
    drag.carried = synth::movedRoots(drag.rows, isTrackSelected(trackId) ? selectedTracks()
                                                                         : std::vector<synth::TrackId>{trackId});
    std::vector<TrackDropPreview::FolderZone> zones;
    std::vector<ReorderDragAnimator::Slot> slots;
    // The "Unassigned automation" section is pinned last: it is never a slot, so it can neither be
    // dragged nor have another track dropped below it.
    for (int i = 0; i < std::min(trackHeaderList_.headers.size(), (int)drag.rows.size()); ++i) {
        const auto& row = drag.rows[(size_t)i];
        const auto isCarried = [&drag](const synth::TrackRow& r) { return indexOfTrack(drag.carried, r.id) >= 0; };
        if (row.kind == synth::TrackKind::Automation || isRowHiddenInFolder(i) ||
            synth::findAncestor(drag.rows, row, isCarried) != nullptr)
            continue;
        auto span = layout.trackSpan(i);
        if (isCarried(row)) {
            span.setEnd(layout.trackSpan(synth::blockEndOf(drag.rows, i) - 1).getEnd());
            const auto* pressed = doc_->getTrack(trackId);
            if (row.id == trackId || (pressed != nullptr && synth::isInsideFolder(doc_->getTracks(), *pressed, row.id)))
                drag.dragged = (int)drag.shown.size();
        } else if (row.kind == synth::TrackKind::Folder) {
            const auto height = (float)layout.trackRowHeight(i);
            zones.push_back({row.id, juce::Range<float>::withStartAndLength((float)layout.trackTop(i) + height * 0.25f,
                                                                            height * 0.5f)});
        }
        drag.shown.push_back(row.id);
        slots.push_back({static_cast<float>(span.getStart()), static_cast<float>(span.getLength())});
    }
    const int pressedKey = drag.dragged;
    if (pressedKey < 0)
        return;
    reorderTrackIds_ = drag.shown;
    const float pointer = trackPointerY(screenY);
    trackReorder_.begin(slots, pressedKey, pointer - slots[static_cast<size_t>(pressedKey)].start, pointer,
                        isShowing());
    dropPreview().begin(std::move(drag), std::move(zones));
    trackReorder_.setAim([this](float at, int computed) { return dropPreview().aim(at, computed); });
    lastDraggedTrackStart_ = slots[static_cast<size_t>(pressedKey)].start;
}

// Made on the first drag.
TrackDropPreview& TimelinePanelComponent::dropPreview() {
    if (dropPreview_ == nullptr) {
        dropPreview_ = std::make_unique<TrackDropPreview>();
        dropPreview_->onFrame = [this] { placeTrackHeaders(); };
        dropPreview_->rowBoundsOf = [this](synth::TrackId id) {
            const auto* header = getTrackHeaderAt(trackIndexOf(id));
            return header != nullptr ? header->getBounds() : juce::Rectangle<int>();
        };
        trackHeaderList_.addChildComponent(*dropPreview_);
    }
    return *dropPreview_;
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
    dropPreview().update(trackReorder_.getInsertionIndex());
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
        trackFrames_.runElapsed(ReorderDragAnimator::kMakeRoomMs + 20.0, [this](double elapsedMs) {
            trackReorder_.paceTo(elapsedMs);
            onTrackReorderFrame();
        });
}

void TimelinePanelComponent::onTrackReorderFrame() {
    trackReorder_.finishIfSettled();
    if (!trackReorder_.isReordering())
        liftedTrackId_ = {};
    placeTrackHeaders();
    trackHeaderList_.repaint();
}

// The drop is the plan the preview showed (TrackDropPlan.h), one edit through the host's undo path. The doc
// notification rebuilds the header column synchronously -- destroying the row whose mouseUp is on the stack (see the
// ORDERING HAZARD note on onRowDragEnded) -- so nothing here touches a row pointer across that call, and
// `committingTrackDrag_` keeps that rebuild from discarding the very gesture being committed.
void TimelinePanelComponent::commitTrackDrag() {
    committingTrackDrag_ = true;
    const auto drop = dropPreview().drop();
    const auto carried = dropPreview().drag().carried;
    // Each held row goes on to its new indent from the one it was held at.
    for (const auto& row : dropPreview().drag().rows)
        if (dropPreview().holds(row.id))
            foldState().setDepth(row.id, foldState().poseOf(row.id).depth + dropPreview().depthShift());
    dropPreview().release();
    if (drop.changes && doc_ != nullptr) {
        // Same no-host fallback TimelineTrackHeaderComponent::performEdit uses: a panel driven directly against a doc
        // still works.
        auto mutate = [this, drop, carried] {
            if (drop.onto.isValid())
                doc_->placeTracks(carried, {drop.onto, {}});
            else
                doc_->setTrackOrder(drop.order, carried);
        };
        if (trackHeaderHost_ != nullptr)
            trackHeaderHost_->performTrackEdit(mutate);
        else
            mutate();
        leaveFoldedRows(drop.folder); // dropped into a collapsed folder: its row takes the selection over
    }
    retargetFolders(true); // also when nothing changed: the held rows ease back to the indent they have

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
    if (trackReorder_.isReordering())
        foldState().holdFor(ReorderDragAnimator::kSettleMs); // rows dropped into a collapsed folder settle, then fold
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
        dropPreview().clear();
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
    dropPreview().abort();
    startTrackFramesIfNeeded();
    onTrackReorderFrame();
}

// An undo/redo that only reordered the tracks, or a move from the keyboard: where each row stands right now, in the old
// order, so the rebuilt rows can glide to their new places the way the drop glided them forward. Empty for any other
// rebuild.
std::vector<TimelinePanelComponent::GlideRow> TimelinePanelComponent::rowsToGlideAfterUndo() const {
    std::vector<GlideRow> rows;
    const bool restoring = undoManager_ != nullptr && undoManager_->isRestoring();
    if (doc_ == nullptr || !(restoring || movingRowsByKey_) || !canAnimateTrackGlide() ||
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
    foldState().holdFor(ReorderDragAnimator::kSettleMs);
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
    if (dropPreview_ != nullptr)
        dropPreview_->clear();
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
        if (key < 0 && reordering && track != nullptr) {
            // A row carried by a folder that has a place of its own keeps its place in the block under that row.
            const auto* carrier = synth::findAncestor(doc_->getTracks(), *track, [this](const synth::Track& folder) {
                return indexOfTrack(reorderTrackIds_, folder.id) >= 0;
            });
            if (carrier != nullptr) {
                const int folderKey = indexOfTrack(reorderTrackIds_, carrier->id);
                const float folderY = folderKey == trackReorder_.getDraggedKey()
                                          ? trackReorder_.getDraggedStart()
                                          : trackReorder_.getLayoutStart(folderKey);
                y = static_cast<int>(std::lround(folderY)) + layout.trackTop(i) -
                    layout.trackTop(trackIndexOf(carrier->id));
            }
        }
        const int rowHeight = layout.trackRowHeight(i);
        // A folded-away row has no height and no presence; one mid-fold fades with its openness. A row starts in from
        // the left by the folders around it, and one the pointer holds by those it would land in.
        const auto pose = foldState().poseOf(header->getTrackId());
        const bool held = dropPreview_ != nullptr && dropPreview_->holds(header->getTrackId());
        const int left = folderIndentPx(pose.depth + (held ? dropPreview_->depthShift() : 0.0f), width);
        header->setVisible(rowHeight > 0);
        header->setAlpha(pose.openness * (held ? dropPreview_->heldAlpha() : 1.0f));
        header->setBounds(left, y, width - left, rowHeight);
        takeLanes().placeHeadersFor(header->getTrackId(), y + rowHeight, {left, width}, rowHeight > 0,
                                    header->getAlpha());
        automationLanes_.placeHeadersFor(header->getTrackId(),
                                         y + rowHeight + takeLanes().blockHeight(header->getTrackId()), {left, width});
        header->setLift(lift);
        if (lift > 0.0f)
            header->toFront(false);
    }
    placeLaneSeamHandles(layout);
    if (dropPreview_ != nullptr)
        dropPreview_->place(trackHeaderList_.getLocalBounds());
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

// Drawn under the rows (each row fills its own bounds): beside the rows inside folders, one line per folder running
// down its block, and where a dragged row will land (exactly where none stands), the dashed marker of its slot.
void TimelinePanelComponent::TrackHeaderList::paint(juce::Graphics& g) {
    g.setColour(synth::theme::themeOf(*this).colors.border);
    paintFolderGuides(g, headers, owner_.rowLayout(), getWidth());
    const auto& reorder = owner_.trackReorder_;
    if (!reorder.isReordering() || !owner_.liftedTrackId_.isValid())
        return;
    const auto* laf = dynamic_cast<const synth::theme::AppLookAndFeel*>(&getLookAndFeel());
    const int key = indexOfTrack(owner_.reorderTrackIds_, owner_.liftedTrackId_);
    if (laf == nullptr || key < 0)
        return;

    const auto left = static_cast<float>(
        owner_.trackHeaderList_.headers.getUnchecked(std::max(0, owner_.trackIndexOf(owner_.liftedTrackId_)))->getX());
    const juce::Rectangle<float> gap(left, reorder.getLayoutStart(key), static_cast<float>(getWidth()) - left,
                                     static_cast<float>(owner_.liftedTrackRowHeight()));
    juce::Path outline;
    outline.addRoundedRectangle(gap.reduced(0.5f), kRowRadius);
    juce::Path dashed;
    const float dashLengths[] = {3.0f, 2.0f};
    juce::PathStrokeType(1.0f).createDashedStroke(dashed, outline, dashLengths, 2);
    // On a folder's row the light on that row says where the drop goes, and says it alone.
    const float ontoFolder = owner_.dropPreview_ != nullptr ? owner_.dropPreview_->ontoAmount() : 0.0f;
    g.setColour(laf->getTheme().colors.border.withMultipliedAlpha(1.0f - ontoFolder));
    g.fillPath(dashed);
}

} // namespace synth::ui
