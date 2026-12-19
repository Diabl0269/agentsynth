// TimelineClipLaneMouse.cpp
//
// Mouse handling: mouseDown/mouseDrag/mouseUp/mouseDoubleClick, drag-preview and
// auto-scroll updates, double-click clip creation, and file drag/drop. TimelineClipLaneArea
// is declared in TimelineClipLaneArea.h; sibling TimelineClipLane*.cpp files in this
// directory hold the rest of the class.

#include "ClipFadeGainHandles.h"
#include "ClipRenderDrop.h"
#include "TimelineClipLaneArea.h"
#include "TimelineClipLaneInternal.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Timeline/EdgeScrollTimer.h"
#include "UI/Timeline/SectionLimitHint.h"
#include "UI/Timeline/SnapWithinView.h"
#include "UI/Timeline/TrackFreezeUi.h"

#include "AppUndoManager.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/EdgeAutoScroll.h"
#include "UI/Timeline/SectionCapMessages.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
// Whether a double-click inside the loop locators authors a clip spanning them instead of the
// one-bar default. Duplicated as a string rather than shared with PreferencesSettingsTab (which
// WRITES it) for the same reason "timelineLoopSelectionArms" is: a one-line string constant is not
// worth a header dependency between a settings tab and a lanes view. DEFAULT TRUE — see
// TimelineClipLaneArea::locatorSpanForDoubleClick.
constexpr const char* kTimelineDoubleClickSpansLocatorsKey = "timelineDoubleClickSpansLocators";
} // namespace

using namespace detail;

//==============================================================================
void TimelineClipLaneArea::mouseDown(const juce::MouseEvent& e) {
    edgeScroll_->press(e.getPosition());
    limitHint_->press();
    if (onPressed)
        onPressed();
    grabKeyboardFocus();
    dragMode_ = DragMode::None;
    pendingEmptyClick_ = false;
    // The beat under the pointer right now — every Move/Resize drag anchors its delta to THIS,
    // not to the pixel it was pressed at, so the drag stays correct if the view scrolls mid-drag
    // (see mouseDownBeat_'s comment).
    mouseDownBeat_ = viewState_.xToBeat((double)e.getPosition().x);
    lastDragPointer_ = e.getPosition();

    if (e.mods.isPopupMenu()) {
        // Inside a live range the range's own verbs win over the clip under the pointer — the
        // range is what the user just made, and a clip menu would act on one clip of it.
        if (activeTool_ == EditTool::Range && rangeRect().contains(e.getPosition())) {
            showRangeContextMenu(e.getPosition());
            return;
        }
        auto hit = hitTestClip(e.getPosition());
        if (!hit)
            return; // empty-space right-click: no menu, selection untouched (GraphEditor's rule)

        if (!selection_.contains(hit->id))
            selection_.setSelection({hit->id});
        repaint();
        showClipContextMenu(hit->id, e.getPosition());
        return;
    }

    if (!e.mods.isLeftButtonDown())
        return;

    // The Range tool drags a time span, not a clip — see TimelineClipLaneRange.cpp.
    if (activeTool_ == EditTool::Range) {
        beginRangeGesture(e);
        return;
    }

    // Every non-Select tool is a click action (Draw's drag included): none of them selects,
    // marquees or trims, so they never reach the pointer logic below.
    if (activeTool_ != EditTool::Select) {
        handleToolMouseDown(e);
        return;
    }

    if (handles_->press(e))
        return; // a fade or gain handle of a selected audio clip

    auto hit = hitTestClip(e.getPosition());
    if (!hit) {
        mouseDownPos_ = e.getPosition();
        if (e.mods.isShiftDown())
            beginMarquee(e.getPosition(), true);
        else
            pendingEmptyClick_ = true; // deferred — see class comment
        return;
    }

    const bool additive = e.mods.isShiftDown() || e.mods.isCommandDown() || e.mods.isCtrlDown();
    if (additive) {
        selection_.toggle(hit->id);
        repaint();
        return; // a modifier-click edits the selection; it never begins a drag
    }

    // A plain click on an already-selected clip keeps the whole group intact so it can be dragged
    // together; clicking anything else collapses the selection onto it (ModuleComponent's rule).
    if (!selection_.contains(hit->id))
        selection_.setSelection({hit->id});

    // A frozen track's clip can be picked (to copy it or find it) but never dragged or resized.
    if (TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, hit->id)) {
        repaint();
        return;
    }
    mouseDownPos_ = e.getPosition();
    activeClip_ = hit->id;

    // hitTestClip() only ever returns a hit when doc_ is non-null, so doc_ is guaranteed live here.
    if (hit->zone == ClipHit::Zone::RightEdge) {
        if (const auto* clip = doc_->getClip(hit->id)) {
            dragMode_ = DragMode::ResizeRight;
            stretchOnce_ = e.mods.isAltDown();
            resizeOriginalStart_ = clip->startBeat;
            resizeOriginalLength_ = clip->lengthBeats;
            previewLength_ = resizeOriginalLength_;
            resizeHeldBySection_ = false;
        }
    } else if (hit->zone == ClipHit::Zone::LeftEdge) {
        if (const auto* clip = doc_->getClip(hit->id)) {
            dragMode_ = DragMode::ResizeLeft;
            stretchOnce_ = e.mods.isAltDown();
            resizeOriginalStart_ = clip->startBeat;
            resizeOriginalLength_ = clip->lengthBeats;
            previewStart_ = resizeOriginalStart_;
            previewLength_ = resizeOriginalLength_;
            resizeHeldBySection_ = false;
        }
    } else {
        // Move: a shared horizontal beat offset PLUS a shared track-row offset (see mouseDrag).
        // Snapshot every SELECTED clip's origin (not just the one grabbed) so a multi-selection
        // moves together by one delta rather than each clip snapping independently.
        //
        // Alt turns the whole gesture into a copy-drag: the originals stay exactly where they are
        // (in the doc AND on screen) and the release commits duplicates at the destination. There
        // is deliberately no Alt-click action — a copy of a clip on top of itself is not something
        // anyone asks for by clicking. Alt is re-read on every drag event (and on a bare modifier
        // change, see modifierKeysChanged), so pressing or releasing it mid-drag flips copy <-> move
        // in place; the value read here only covers a press that never becomes a drag.
        dragMode_ = DragMode::Move;
        copyDrag_ = e.mods.isAltDown();
        copyGhostFade_->snapTo(copyDrag_);
        dragClips_.clear();
        const auto& tracks = doc_->getTracks();
        for (auto id : selection_.getSelected()) {
            const auto* clip = doc_->getClip(id);
            if (clip == nullptr)
                continue;
            int trackIndex = 0;
            for (int i = 0; i < (int)tracks.size(); ++i)
                for (const auto& candidate : tracks[(std::size_t)i].clips)
                    if (candidate.id == id)
                        trackIndex = i;
            dragClips_.push_back({id, clip->startBeat, clip->lengthBeats, trackIndex});
        }
        previewDeltaBeats_ = 0.0;
        previewRowDelta_ = 0;
        renderDrop_->press();
    }

    repaint();
}

void TimelineClipLaneArea::mouseDrag(const juce::MouseEvent& e) {
    if (dragMode_ == DragMode::Range) {
        updateRangeGesture(e.getPosition());
        return;
    }
    if (dragMode_ == DragMode::Draw) {
        updateDrawGesture(e);
        return;
    }
    // Split/Glue/Erase/Mute already acted on the press; dragging one of them does nothing at all
    // (no marquee, no move) rather than something the icon never promised.
    if (activeTool_ != EditTool::Select)
        return;

    if (pendingEmptyClick_) {
        // A plain press on empty space that becomes a drag turns into a (non-additive) marquee —
        // there is no drag-to-pan gesture here (scrolling is wheel-only).
        pendingEmptyClick_ = false;
        beginMarquee(mouseDownPos_, false);
    }

    if (dragMode_ == DragMode::Marquee) {
        updateMarquee(e.getPosition());
        return;
    }
    if (dragMode_ == DragMode::Handle) {
        handles_->drag(e);
        return;
    }

    if (dragMode_ == DragMode::None || doc_ == nullptr)
        return;

    if (dragMode_ == DragMode::Move)
        setCopyDrag(e.mods.isAltDown());
    else
        stretchOnce_ = e.mods.isAltDown(); // an edge drag: Option stretches this one drag
    lastDragPointer_ = e.getPosition();
    updateDragPreviewFromLastPointer();
    updateMoveCursor();
    updateAutoScrollArming();
    repaint();
}

// Option flips a live drag on its own, without the pointer moving: a body drag between move and copy, an edge drag
// between the Sizing field's mode and a one-off stretch. This is the fast path; the drag's own frames read the live key
// state too (edgeScroll_->onDragFrame, set in the constructor), for when the OS sends the change elsewhere or not at
// all.
void TimelineClipLaneArea::modifierKeysChanged(const juce::ModifierKeys& mods) {
    if (dragMode_ == DragMode::Move) {
        setCopyDrag(mods.isAltDown());
    } else if ((dragMode_ == DragMode::ResizeLeft || dragMode_ == DragMode::ResizeRight) &&
               stretchOnce_ != mods.isAltDown()) {
        stretchOnce_ = mods.isAltDown();
        repaint();
    }
    juce::Component::modifierKeysChanged(mods); // keep the default bubbling to the parent
}

// Runs against the (possibly just-scrolled) view state, factored out of mouseDrag() so a real
// pointer move and an auto-scroll tick (which has no MouseEvent of its own) can't drift apart. The glide of the
// drawn clips onto each new snapped step wraps it in updateDragPreviewFromLastPointer (TimelineClipLaneDragGlide.cpp).
void TimelineClipLaneArea::stepDragPreview() {
    if (dragMode_ == DragMode::None || doc_ == nullptr)
        return;

    // BEAT-anchored, not pixel-anchored: the delta is xToBeat(current x) - xToBeat(the beat the
    // pointer was over at mouseDown), so a view scroll that happens mid-drag (an edge-scroll tick,
    // or in principle any other scroll) is baked into xToBeat's OWN firstVisibleBeat term rather
    // than silently invalidating a pixel-space delta computed against the OLD scroll position. It
    // also happens to fix the same latent drift under a mid-drag zoom change, for the same reason.
    // A real pointer can leave the window mid-drag: the clips are drawn at the pointer kept inside the lane (the edge
    // scroll still reads the real one, so past the edge is full speed).
    const int pointerX = keepInsideSpan(lastDragPointer_.x, 0, getWidth());
    const double deltaBeats = viewState_.xToBeat((double)pointerX) - mouseDownBeat_;
    const double beatsPerBar = currentBeatsPerBar();
    // The visible span, so a coarse snap never rounds the dragged edge to a line past the lane's edge.
    const double viewLow = viewState_.xToBeat(0.0);
    const double viewHigh = viewState_.xToBeat(std::max(0.0, (double)getWidth() - 1.0));

    if (dragMode_ == DragMode::Move) {
        double anchorOriginal = 0.0;
        for (const auto& origin : dragClips_)
            if (origin.id == activeClip_)
                anchorOriginal = origin.originalStart;

        // The grabbed spot is what must stay visible: the clip's start may sit left of it by the grab offset.
        const double grab = mouseDownBeat_ - anchorOriginal;
        const double snappedAnchorStart =
            snapBeatWithin(viewState_, anchorOriginal + deltaBeats, beatsPerBar, viewLow - grab, viewHigh - grab);
        double delta = snappedAnchorStart - anchorOriginal;

        // Clamp so no dragged clip's start goes negative — the whole group is held back together
        // rather than letting the front of the pack clip at 0 while the rest keep sliding.
        double minOriginal = 0.0;
        bool first = true;
        for (const auto& origin : dragClips_) {
            if (first || origin.originalStart < minOriginal)
                minOriginal = origin.originalStart;
            first = false;
        }
        delta = std::max(delta, -minOriginal);

        previewDeltaBeats_ = delta;

        // Vertical: one row delta for the WHOLE selection, legal only if every clip's destination
        // row exists and accepts its payload (TimelineDoc::moveClipToTrack's kind rule — an audio
        // clip onto an Audio row, a MIDI clip onto a Midi one, neither onto Automation). An
        // illegal drop clamps back to 0 — a same-lane move, i.e. exactly what this drag did before
        // it could cross tracks — rather than dropping the clips that would have fitted.
        // Clamping the whole group rather than dropping just the clips that would fit is
        // deliberate: a partial drop would silently tear a selection apart.
        // How many rows the pointer has moved: the track whose top is nearest the press row's top
        // plus the pointer's travel (-1 = dragged past either end, which is an illegal drop: no row move).
        const auto layout = getRowLayout();
        const int pressRow = layout.trackIndexAtY(mouseDownPos_.y + (int)std::llround(viewState_.trackScrollY));
        const int destPressRow =
            pressRow < 0 ? -1 : layout.trackIndexNearestTop(pressRow, lastDragPointer_.y - mouseDownPos_.y);
        int rowDelta = (pressRow < 0 || destPressRow < 0) ? 0 : destPressRow - pressRow;
        if (rowDelta != 0) {
            const auto& tracks = doc_->getTracks();
            for (const auto& origin : dragClips_) {
                const int destRow = origin.trackIndex + rowDelta;
                const auto* clip = doc_->getClip(origin.id);
                if (clip == nullptr || !juce::isPositiveAndBelow(destRow, (int)tracks.size())) {
                    rowDelta = 0;
                    break;
                }
                const auto destKind = tracks[(std::size_t)destRow].kind;
                const auto neededKind = clip->assetRef.isNotEmpty() ? synth::TrackKind::Audio : synth::TrackKind::Midi;
                if (destKind != neededKind) {
                    rowDelta = 0;
                    break;
                }
            }
        }
        // Over an audio row a MIDI drag renders there instead of moving: the clips then stay where they are.
        renderDrop_->update(lastDragPointer_, previewDeltaBeats_);
        previewRowDelta_ = renderDrop_->active() ? 0 : rowDelta;
    } else if (dragMode_ == DragMode::ResizeRight) {
        const double rawEnd = resizeOriginalStart_ + resizeOriginalLength_ + deltaBeats;
        const double snappedEnd = snapBeatWithin(viewState_, rawEnd, beatsPerBar, viewLow, viewHigh);
        // A clip inside a section stops at the end of the placement it starts in (no sections: unchanged).
        const double cappedEnd = doc_->capToPlacementEnd(resizeOriginalStart_, snappedEnd);
        resizeHeldBySection_ = cappedEnd < snappedEnd - 1e-9;
        previewLength_ = std::max(cappedEnd - resizeOriginalStart_, kMinClipLengthBeats);
    } else if (dragMode_ == DragMode::ResizeLeft) {
        const double end = resizeOriginalStart_ + resizeOriginalLength_;
        const double rawStart = resizeOriginalStart_ + deltaBeats;
        const double snappedStart = snapBeatWithin(viewState_, rawStart, beatsPerBar, viewLow, viewHigh);
        // A clip inside a section stops at the start of the placement it starts in (no sections: at beat 0).
        const auto* placement = doc_->placementAt(resizeOriginalStart_);
        const double floorBeat = placement != nullptr ? placement->startBeat : 0.0;
        resizeHeldBySection_ = placement != nullptr && snappedStart < floorBeat - 1e-9;
        previewStart_ = juce::jlimit(floorBeat, end - kMinClipLengthBeats, snappedStart);
        previewLength_ = end - previewStart_;
    }
}

// Starts the timer only while a Move/Resize drag is live AND the pointer sits inside an edge zone
// of this component's width; stopped the moment either condition stops holding — mouseUp (see
// mouseUp), a tool switch cancelling the drag (see setActiveTool), or the pointer dragging back
// into the dead middle band (see autoScrollTick).
void TimelineClipLaneArea::updateAutoScrollArming() {
    const bool dragging =
        dragMode_ == DragMode::Move || dragMode_ == DragMode::ResizeLeft || dragMode_ == DragMode::ResizeRight;
    edgeScroll_->track(dragging, lastDragPointer_, getLocalBounds());
}

// One tick scrolls viewState_ by edgeScrollVelocity(...)/pixelsPerBeat beats, re-derives the drag
// preview from the LAST known pointer position (mouseDrag never re-fires on its own), and repaints
// — mirroring TimelinePlayheadOverlay::timerCallback's protected-for-tests pattern.
void TimelineClipLaneArea::autoScrollTick() {
    // The drag can have ended (mouseUp) or moved out of the zone since the last arming check
    // without another tick having run updateAutoScrollArming() itself — re-check both here rather
    // than trusting the timer's own "it was armed a tick ago" state.
    const bool dragging =
        dragMode_ == DragMode::Move || dragMode_ == DragMode::ResizeLeft || dragMode_ == DragMode::ResizeRight;
    if (!dragging) {
        edgeScroll_->stop();
        return;
    }
    if (edgeScroll_->scrollView(viewState_) == 0.0)
        return; // pinned at beat 0, or easing below a pixel: nothing moved
    // The pointer hasn't moved (no MouseEvent fired this tick) — the view did, so the preview has
    // to be re-derived against the NEW firstVisibleBeat from the same last-known pointer position.
    updateDragPreviewFromLastPointer();
    if (onViewScrolledByDrag)
        onViewScrolledByDrag();
    repaint();
}

// Every drag keeps its state apart from the document until the release, so abandoning one is a reset: the document is
// never touched, nothing reaches the undo manager, and the release that follows finds no drag mode and does nothing.
// The clip selection is view state and stays as the press left it (a marquee puts back what it replaced).
bool TimelineClipLaneArea::cancelDrag() {
    if (dragMode_ == DragMode::None)
        return false;
    edgeScroll_->stop();
    limitHint_->hide();

    switch (dragMode_) {
    case DragMode::Range:
        cancelRangeGesture();
        break;
    case DragMode::Draw:
        cancelDrawGesture();
        break;
    case DragMode::Marquee:
        selection_.setSelection(marqueeBaseSelection_);
        endMarquee();
        break;
    case DragMode::Handle:
        handles_->cancel();
        break;
    case DragMode::Move:
    case DragMode::ResizeLeft:
    case DragMode::ResizeRight:
        break;
    case DragMode::None:
        break;
    }

    dragMode_ = DragMode::None;
    dragClips_.clear();
    previewDeltaBeats_ = 0.0;
    previewRowDelta_ = 0;
    copyDrag_ = false;
    copyGhostFade_->snapTo(false);
    renderDrop_->end();
    stretchOnce_ = false;
    pendingEmptyClick_ = false;
    applyToolCursor();
    repaint();
    return true;
}

void TimelineClipLaneArea::mouseUp(const juce::MouseEvent& e) {
    // The release always ends whatever drag was in flight, so the edge-scroll timer never outlives
    // it — stopped unconditionally rather than only from the Move/Resize branches below, since a
    // marquee/pendingEmptyClick release reaches this point too and the timer must not care which.
    edgeScroll_->stop();
    limitHint_->hide(); // it said its piece during the drag: the release adds no toast

    if (dragMode_ == DragMode::Range) {
        endRangeGesture();
        return;
    }
    if (dragMode_ == DragMode::Draw) {
        commitDrawGesture();
        return;
    }
    // The four click tools committed on the press; there is nothing left for the release to do
    // (and nothing of theirs to reset — they never entered a drag mode).
    if (activeTool_ != EditTool::Select)
        return;

    if (dragMode_ == DragMode::Marquee) {
        endMarquee();
        dragMode_ = DragMode::None;
        pendingEmptyClick_ = false;
        return;
    }

    if (dragMode_ == DragMode::Handle) {
        handles_->release();
        dragMode_ = DragMode::None;
        return;
    }

    if (pendingEmptyClick_) {
        pendingEmptyClick_ = false;
        if (!e.mods.isPopupMenu()) // right-click keeps the selection (GraphEditor's rule)
            selection_.clear();
        repaint();
        return;
    }

    // A drop on an audio row renders (or, blocked, does nothing) in place of the move.
    const bool rendered = dragMode_ == DragMode::Move && renderDrop_->release();
    if (doc_ != nullptr && !rendered) {
        const bool moved = std::abs(previewDeltaBeats_) > 1e-9 || previewRowDelta_ != 0;
        if (dragMode_ == DragMode::Move && moved) {
            // Destination track ids are resolved BEFORE the mutation: track ids and their order
            // are stable across the clip moves below, but the clip vectors they hold are not.
            const auto clips = dragClips_;
            const double delta = previewDeltaBeats_;
            const int rowDelta = previewRowDelta_;
            const bool copying = copyDrag_;
            std::vector<synth::TrackId> destTracks;
            destTracks.reserve(clips.size());
            const auto& tracks = doc_->getTracks();
            for (const auto& origin : clips) {
                const int destRow = origin.trackIndex + rowDelta;
                destTracks.push_back(juce::isPositiveAndBelow(destRow, (int)tracks.size())
                                         ? tracks[(std::size_t)destRow].id
                                         : synth::TrackId{});
            }

            // What the drag shows is where the drop lands: a moved clip where it is drawn now, a copy on its ghost.
            // The commit's refresh glides from there (glideChangedClips), so a drop that also stamps the section's
            // other repeat does not replay the move from where the clips were before the drag.
            // A copy is keyed by where its ghost is (negative keys never name a clip): the drop's own stamp can give
            // the landed copy a new id, or make it in place of a duplicate that never happens.
            const auto layout = getRowLayout();
            dropShown_.clear();
            for (const auto& [id, rest] : dragRestRects())
                if (!copying)
                    dropShown_[id] = clipGlide_->drawnAt(id, rest);
            for (std::size_t i = 0; copying && i < clips.size(); ++i)
                dropShown_[-(std::int64_t)i - 1] = dragGhostRectFor(layout, clips[i]).toFloat();

            std::vector<synth::ClipId> newIds;
            std::vector<synth::SectionGrowth> grown;
            auto mutate = [this, clips, destTracks, delta, copying, &newIds, &grown] {
                // One refresh for the whole drop: the lane compares the clips before the drag with where they all
                // landed, instead of seeing each step (a copy dropped after its source, then moved and restamped).
                const synth::TimelineDoc::NotificationBatch oneRefresh(*doc_);
                if (copying) {
                    // Option makes the section longer so every copy fits whole; the drop opens the time first and
                    // the copies land at their starts shifted by what grew before them.
                    std::vector<std::pair<double, double>> spans;
                    for (std::size_t i = 0; i < clips.size(); ++i)
                        if (destTracks[i].isValid())
                            spans.emplace_back(clips[i].originalStart + delta,
                                               clips[i].originalStart + delta + clips[i].lengthBeats);
                    grown = doc_->growSectionsToFit(spans, currentBeatsPerBar(), secondsPerBeat());
                }
                for (std::size_t i = 0; i < clips.size(); ++i) {
                    const auto& origin = clips[i];
                    const double newStart = synth::TimelineDoc::beatAfterGrowth(grown, origin.originalStart + delta);
                    if (!destTracks[i].isValid())
                        continue;
                    if (!copying) {
                        // moveClipToTrack onto the clip's OWN track is documented to behave
                        // exactly like moveClip, so the same-lane drag is unchanged by this path.
                        doc_->moveClipToTrack(origin.id, destTracks[i], newStart);
                        doc_->capClipToPlacement(origin.id);
                        continue;
                    }
                    // duplicateClip drops the copy immediately after its source; the move is what
                    // puts it where the user actually dropped it.
                    const auto dup = doc_->duplicateClip(origin.id);
                    if (!dup.isValid())
                        continue;
                    doc_->moveClipToTrack(dup, destTracks[i], newStart);
                    newIds.push_back(dup);
                }
            };
            if (undoManager_)
                undoManager_->recordTimelineChange(*doc_, mutate);
            else
                mutate();
            dropShown_.clear();
            if (!grown.empty() && onClipCappedBySection)
                onClipCappedBySection(kSectionGrownForClipToast);

            // A copy-drag ends with the COPIES selected — the user's attention is on what they
            // just made, and the next drag should move it rather than the original.
            if (copying && !newIds.empty())
                selection_.setSelection(newIds);
        } else if (const auto stretch = audioStretchDrop()) {
            onAudioClipStretchRequested(activeClip_, stretch->first, stretch->second);
        } else if (dragMode_ == DragMode::ResizeRight && std::abs(previewLength_ - resizeOriginalLength_) > 1e-9) {
            // ONE undo step, through the sizing rule the preview painted with. An audio clip only changes length.
            const auto id = activeClip_;
            const double newLength = previewLength_;
            const double newEnd = resizeOriginalStart_ + previewLength_;
            const auto mode = dragSizingMode();
            auto mutate = [this, id, newLength, newEnd, mode] {
                if (!doc_->resizeClipEdge(id, synth::ClipEdge::Right, mode, newEnd))
                    doc_->resizeClip(id, newLength);
            };
            if (undoManager_)
                undoManager_->recordTimelineChange(*doc_, mutate);
            else
                mutate();
        } else if (dragMode_ == DragMode::ResizeLeft && std::abs(previewStart_ - resizeOriginalStart_) > 1e-9) {
            const auto id = activeClip_;
            const double newStart = previewStart_;
            const double newLength = previewLength_;
            // ONE undo step, through the sizing rule the preview painted with (TimelineDoc::resizeClipEdge); an
            // audio clip moves its start and resizes so the end stays fixed.
            const auto mode = dragSizingMode();
            auto mutate = [this, id, newStart, newLength, mode] {
                if (!doc_->resizeClipEdge(id, synth::ClipEdge::Left, mode, newStart)) {
                    doc_->moveClip(id, newStart);
                    doc_->resizeClip(id, newLength);
                }
            };
            if (undoManager_)
                undoManager_->recordTimelineChange(*doc_, mutate);
            else
                mutate();
        }
    }

    if (dragMode_ == DragMode::Move)
        applyToolCursor(); // the grab/copy cursor ends with the move
    dragMode_ = DragMode::None;
    dragClips_.clear();
    previewDeltaBeats_ = 0.0;
    previewRowDelta_ = 0;
    copyDrag_ = false;
    copyGhostFade_->snapTo(false);
    renderDrop_->end();
    stretchOnce_ = false;
    repaint();
}

// Double-clicking a clip opens the piano roll for it (onClipDoubleClicked with the hit clip's id).
// Double-clicking EMPTY lane space authors content on the row under the pointer instead: a Midi
// track gets a clip at the floor-snapped beat, selected, and fires onClipDoubleClicked for it too
// (so "double-click empty space" lands straight in the note editor); an Audio track asks for a
// file through audioFileChooser_ and reports the choice as onAudioFileDropped, the same seam a
// file drop uses. An Automation row, and a double-click below the last row, do nothing.
//
// The MIDI clip's span is one bar, EXCEPT when the click lands inside a real loop-locator span and
// the "double-click spans locators" preference is on (default) — it then spans the locators
// exactly. See locatorSpanForDoubleClick for the full set of conditions. Either way the clip stops at the
// end of the section placement it starts in (TimelineDoc::capToPlacementEnd, in createMidiClipAt).
void TimelineClipLaneArea::mouseDoubleClick(const juce::MouseEvent& e) {
    // Authoring double-clicks belong to the pointer. With a tool active the first click already
    // did the tool's job (and Draw already created a clip), so a second one must not also open a
    // roll or a file chooser.
    if (activeTool_ != EditTool::Select)
        return;
    if (handles_->doubleClick(e))
        return; // a curve dot straightens its fade; the clip under it does not open

    if (auto hit = hitTestClip(e.getPosition())) {
        if (doc_ != nullptr && TrackFreezeUi::refuseClipEdit(freezeUi_, *doc_, hit->id))
            return; // its editors are closed to a frozen track
        if (onClipDoubleClicked)
            onClipDoubleClicked(hit->id);
        return;
    }

    // Empty lane space: author content on the row under the pointer (see the per-kind contract
    // above).
    if (doc_ == nullptr)
        return;
    const auto row = trackIndexAt(e.getPosition());
    if (!row)
        return;

    const auto& track = doc_->getTracks()[(std::size_t)*row];
    if (TrackFreezeUi::refuseEdit(freezeUi_, *doc_, track.id))
        return;
    const double rawBeat = viewState_.xToBeat((double)e.getPosition().x);
    const double startBeat = floorSnappedBeatAt(rawBeat);

    switch (track.kind) {
    case synth::TrackKind::Midi:
        // Preference ON + a real locator span the click landed inside => the new clip spans the
        // locators exactly. Otherwise the one-bar default, unchanged (see
        // locatorSpanForDoubleClick).
        if (const auto span = locatorSpanForDoubleClick(rawBeat))
            createMidiClipAt(track.id, span->first, span->second - span->first);
        else
            createMidiClipAt(track.id, startBeat);
        break;
    case synth::TrackKind::Audio:
        requestAudioFileFor(track.id, startBeat);
        break;
    case synth::TrackKind::Folder:
    case synth::TrackKind::Automation:
        break; // no-op: an automation row's content is breakpoints, authored in the lane editor
    }
}

// `clickedBeat` is the RAW (unsnapped) beat under the pointer: snapping first could push a click
// that landed outside the locator span into it (or the reverse), and the question being asked is
// where the user actually clicked.
std::optional<std::pair<double, double>> TimelineClipLaneArea::locatorSpanForDoubleClick(double clickedBeat) const {
    if (transport_ == nullptr)
        return std::nullopt;

    // Read at use time, defaulting to ON: an install that never opens the Preferences tab gets the
    // new behaviour, which is the point of shipping it as the default. Duplicated string key rather
    // than a shared header, exactly like "timelineLoopSelectionArms".
    bool enabled = true;
    if (appProperties_ != nullptr)
        if (auto* settings = appProperties_->getUserSettings())
            enabled = settings->getBoolValue(kTimelineDoubleClickSpansLocatorsKey, true);
    if (!enabled)
        return std::nullopt;

    const auto snap = transport_->getPositionSnapshot();
    // A degenerate span (end <= start) is also what "no locators set yet" looks like — either way
    // there is nothing to span, so the one-bar default stands.
    if (!(snap.loopEndPpq > snap.loopStartPpq))
        return std::nullopt;
    // Half-open on purpose: a click exactly ON the right locator is a click in the bar AFTER the
    // loop, and authoring a locator-length clip there would run past where the user pointed.
    if (!(clickedBeat >= snap.loopStartPpq && clickedBeat < snap.loopEndPpq))
        return std::nullopt;

    return std::make_pair(snap.loopStartPpq, snap.loopEndPpq);
}

// `lengthOverride` unset means the historical ONE BAR at the transport's current time signature (4
// beats with no transport) — the same beatsPerBar the Snap::Bar grid uses, so a bar-snapped clip
// fills exactly one grid cell.
void TimelineClipLaneArea::createMidiClipAt(synth::TrackId track, double startBeat,
                                            std::optional<double> lengthOverride) {
    if (doc_ == nullptr)
        return;
    const auto* trackPtr = doc_->getTrack(track);
    if (trackPtr == nullptr || TrackFreezeUi::refuseEdit(freezeUi_, *doc_, track))
        return;

    // A non-positive override is ignored rather than passed to addClip, which would reject it and
    // author nothing.
    // A clip made by a gesture stops at the end of the section placement it starts in so it never
    // crosses into the next section for the section sync to rewrite.
    const double wantedLength =
        lengthOverride.has_value() && *lengthOverride > 0.0 ? *lengthOverride : currentBeatsPerBar();
    const double lengthBeats = doc_->capToPlacementEnd(startBeat, startBeat + wantedLength) - startBeat;
    const juce::String name = "Clip " + juce::String((int)trackPtr->clips.size() + 1);

    synth::ClipId newId;
    auto mutate = [this, track, startBeat, lengthBeats, name, &newId] {
        newId = doc_->addClip(track, startBeat, lengthBeats, name);
    };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();

    if (!newId.isValid())
        return; // rejected (the track is at kMaxClipsPerTrack): nothing to select or open

    selection_.setSelection({newId});
    repaint();
    // Straight into the note editor — the whole point of the gesture is that the user does not have
    // to find a second one to start drawing notes.
    if (onClipDoubleClicked)
        onClipDoubleClicked(newId);
}

void TimelineClipLaneArea::requestAudioFileFor(synth::TrackId track, double startBeat) {
    if (!audioFileChooser_ || !onAudioFileDropped ||
        (doc_ != nullptr && TrackFreezeUi::refuseEdit(freezeUi_, *doc_, track)))
        return;

    // The real chooser is async, so the callback may outlive this component (a theme reload or a
    // panel rebuild while the dialog is open) — SafePointer, not a raw `this`.
    juce::Component::SafePointer<TimelineClipLaneArea> safe(this);
    audioFileChooser_([safe, track, startBeat](const juce::File& file) {
        if (safe == nullptr || file == juce::File())
            return;
        if (safe->onAudioFileDropped)
            safe->onAudioFileDropped(track, startBeat, file);
    });
}

void TimelineClipLaneArea::launchAudioFileChooser(std::function<void(const juce::File&)> onChosen) {
    fileChooser_ = std::make_unique<juce::FileChooser>(
        "Add Audio Clip", juce::File::getSpecialLocation(juce::File::userDocumentsDirectory),
        audioFormats_.getWildcardForAllFormats());
    fileChooser_->launchAsync(juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                              [onChosen = std::move(onChosen)](const juce::FileChooser& fc) {
                                  const auto file = fc.getResult();
                                  if (file != juce::File() && onChosen)
                                      onChosen(file);
                              });
}

//==============================================================================
bool TimelineClipLaneArea::isReadableAudioFile(const juce::File& file) const {
    return audioFormats_.findFormatForFileExtension(file.getFileExtension()) != nullptr;
}

juce::File TimelineClipLaneArea::firstAudioFileIn(const juce::StringArray& files) const {
    for (const auto& path : files) {
        const juce::File file(path);
        if (isReadableAudioFile(file))
            return file;
    }
    return {};
}

int TimelineClipLaneArea::dropRowFor(const juce::StringArray& files, int x, int y) const {
    if (doc_ == nullptr || firstAudioFileIn(files) == juce::File())
        return -1;
    const auto row = trackIndexAt({x, y});
    if (!row)
        return -1;
    // Audio rows only: a MIDI/Automation row cannot hold an asset, so it neither highlights nor
    // accepts a drop; nor does a frozen one.
    const auto& track = doc_->getTracks()[(std::size_t)*row];
    return track.kind == synth::TrackKind::Audio && !track.freeze.active() ? *row : -1;
}

void TimelineClipLaneArea::setFileDropRow(int row) {
    if (row == fileDropRow_)
        return; // repaint ONLY on a row change — a drag reports every pixel of movement
    const auto layout = getRowLayout();
    const int previous = fileDropRow_;
    fileDropRow_ = row;
    if (previous >= 0)
        repaint(rowBounds(layout, previous));
    if (fileDropRow_ >= 0)
        repaint(rowBounds(layout, fileDropRow_));
}

bool TimelineClipLaneArea::isInterestedInFileDrag(const juce::StringArray& files) {
    return firstAudioFileIn(files) != juce::File();
}

// The empty space under the last track (or the whole area when there are no tracks): a drop there makes a new audio
// track. It needs the owner's callback, so a lane area with none shows no hint and takes no drop there.
bool TimelineClipLaneArea::isBelowTracks(juce::Point<int> pos) const {
    return doc_ != nullptr && onAudioFileDroppedBelowTracks && pos.y >= 0 &&
           pos.y + (int)std::llround(viewState_.trackScrollY) >= getRowLayout().totalHeight();
}

juce::Rectangle<int> TimelineClipLaneArea::belowTracksStrip() const {
    if (doc_ == nullptr)
        return {};
    constexpr int kInset = 3;
    const int top = getRowLayout().totalHeight() - (int)std::llround(viewState_.trackScrollY);
    return juce::Rectangle<int>(kInset, top + kInset, getWidth() - 2 * kInset, getRowHeight() - 2 * kInset)
        .getIntersection(getLocalBounds());
}

void TimelineClipLaneArea::setBelowTracksHint(bool on) {
    if (on == belowTracksHint_)
        return;
    belowTracksHint_ = on;
    repaint(belowTracksStrip());
}

void TimelineClipLaneArea::fileDragMove(const juce::StringArray& files, int x, int y) {
    setFileDropRow(dropRowFor(files, x, y));
    setBelowTracksHint(firstAudioFileIn(files) != juce::File() && isBelowTracks({x, y}));
}

void TimelineClipLaneArea::fileDragExit(const juce::StringArray& files) {
    juce::ignoreUnused(files);
    setFileDropRow(-1);
    setBelowTracksHint(false);
}

void TimelineClipLaneArea::filesDropped(const juce::StringArray& files, int x, int y) {
    const auto file = firstAudioFileIn(files);
    const bool below = file != juce::File() && isBelowTracks({x, y});
    const int row = dropRowFor(files, x, y);
    setFileDropRow(-1);
    setBelowTracksHint(false);
    if (file == juce::File() || doc_ == nullptr)
        return;

    if (const auto frozenRow = trackIndexAt({x, y}); frozenRow && !below && row < 0)
        TrackFreezeUi::refuseEdit(freezeUi_, *doc_,
                                  doc_->getTracks()[(std::size_t)*frozenRow].id); // says why it ignores the drop
    const double startBeat = floorSnappedBeatAt(viewState_.xToBeat((double)x));
    if (below)
        onAudioFileDroppedBelowTracks(startBeat, file);
    else if (row >= 0 && onAudioFileDropped)
        onAudioFileDropped(doc_->getTracks()[(std::size_t)row].id, startBeat, file);
}

void TimelineClipLaneArea::mouseMove(const juce::MouseEvent& e) {
    if (activeTool_ != EditTool::Select) {
        // The tool cursor was set once, on the tool change / on entry — a move never rebuilds or
        // re-sets it. The only per-move work any tool does is the Split preview, and even that
        // only repaints when the snapped beat or the hovered clip actually changes.
        if (activeTool_ == EditTool::Split)
            updateSplitPreview(e.getPosition());
        return;
    }

    if (handles_->setCursorAt(e.getPosition()))
        return;
    auto hit = hitTestClip(e.getPosition());
    if (hit && (hit->zone == ClipHit::Zone::LeftEdge || hit->zone == ClipHit::Zone::RightEdge))
        setMouseCursor(juce::MouseCursor::LeftRightResizeCursor);
    else
        setMouseCursor(juce::MouseCursor::NormalCursor);
}

// mouseEnter re-applies the tool cursor because it is NOT set per mouse-move (see setActiveTool).
void TimelineClipLaneArea::mouseEnter(const juce::MouseEvent&) { applyToolCursor(); }

// mouseExit drops the Split tool's hover preview so a line never survives the pointer leaving the
// lanes.
void TimelineClipLaneArea::mouseExit(const juce::MouseEvent&) { clearToolPreviews(); }

// A theme switch is the only thing that changes what a tool cursor looks like, so it is the only
// thing that pays for rebuilding them.
void TimelineClipLaneArea::lookAndFeelChanged() {
    toolCursorsBuilt_ = false; // re-tinted icons -> different cursor images
    applyToolCursor();
}

void TimelineClipLaneArea::tickAutoScrollForTest() { edgeScroll_->frameForTest(); }

bool TimelineClipLaneArea::isAutoScrollTimerRunningForTest() const noexcept { return edgeScroll_->isRunning(); }

} // namespace synth::ui
