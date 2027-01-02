// TimelineClipLaneArea -- a live clip drag (an edge or a whole clip) with snap on: the preview jumps from grid line to
// grid line, and the drawn clip, with the notes inside it, glides onto each new line through clipGlide_, the tween an
// undo or redo uses. The preview (what hit tests and the drop read) is final at once; only the drawing trails it.
// The class is declared in TimelineClipLaneArea.h.

#include "TimelineClipLaneArea.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRenderDrop.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <cmath>
#include <map>

namespace synth::ui {

namespace {

// With snap off the preview moves a pixel or less per pointer event; easing each of those would only lag the clip
// behind the pointer, so a step has to be a real jump to glide.
constexpr float kMinGlideStepPx = 1.0f;

bool isJump(juce::Rectangle<float> from, juce::Rectangle<float> to) {
    return std::abs(from.getX() - to.getX()) >= kMinGlideStepPx ||
           std::abs(from.getRight() - to.getRight()) >= kMinGlideStepPx ||
           std::abs(from.getY() - to.getY()) >= kMinGlideStepPx ||
           std::abs(from.getBottom() - to.getBottom()) >= kMinGlideStepPx;
}

synth::ClipNoteGlide noteGlideFor(synth::ClipSizingMode mode) {
    switch (mode) {
    case synth::ClipSizingMode::Trim:
        return synth::ClipNoteGlide::Stay;
    case synth::ClipSizingMode::CarryContents:
        return synth::ClipNoteGlide::Shift;
    case synth::ClipSizingMode::Stretch:
        return synth::ClipNoteGlide::Scale;
    }
    return synth::ClipNoteGlide::Stay;
}

} // namespace

std::map<std::int64_t, juce::Rectangle<float>> TimelineClipLaneArea::dragRestRects() const {
    std::map<std::int64_t, juce::Rectangle<float>> rects;
    const auto layout = getRowLayout();
    for (const auto& row : clipRows(layout))
        for (const auto& clip : *row.clips) {
            bool shown = resizePreviewFor(clip).has_value();
            if (dragMode_ == DragMode::Move) // a copy drag's originals rest at home, so they never jump while it lasts
                for (const auto& origin : dragClips_)
                    shown = shown || origin.id == clip.id;
            if (!shown)
                continue;
            const auto geometry = effectiveGeometryFor(clip);
            rects[clip.id.value] = computeClipRect(viewState_, layout, effectiveRowFor(clip.id, row.ref, layout),
                                                   geometry.start, geometry.length)
                                       .toFloat();
        }
    return rects;
}

// The check looks at every dragged clip's destination row and at the row under the pointer (where a render drop
// would land), so one frozen member holds the whole selection, sideways moves and Option copies included.
bool TimelineClipLaneArea::refuseFrozenDrop(const TimelineRowLayout& layout, int rowStep) {
    const auto& tracks = doc_->getTracks();
    const auto frozenAt = [&](int trackIndex) {
        const bool frozen =
            juce::isPositiveAndBelow(trackIndex, (int)tracks.size()) && tracks[(std::size_t)trackIndex].freeze.active();
        return frozen ? tracks[(std::size_t)trackIndex].id : synth::TrackId{};
    };
    synth::TrackId frozen;
    if (std::abs(previewDeltaBeats_) > 1e-9 || rowStep != 0) { // a drag that changes nothing is refused nothing
        frozen = frozenAt(layout.hitAtY(lastDragPointer_.y + (int)std::llround(viewState_.trackScrollY)).trackIndex);
        for (const auto& origin : dragClips_) {
            const int destRow = layout.indexOfRow(origin.row) + rowStep;
            if (!frozen.isValid() && juce::isPositiveAndBelow(destRow, (int)layout.rows().size()))
                frozen = frozenAt(layout.rows()[(std::size_t)destRow].track);
        }
    }

    if (frozen != frozenDropTrack_) {
        const bool wasRefused = frozenDropTrack_.isValid();
        frozenDropTrack_ = frozen;
        copyGhostFade_->setShown(copyDrag_ && !frozen.isValid());
        if (frozen.isValid())
            TrackFreezeUi::refuseEdit(freezeUi_, *doc_, frozen); // said once, as the pointer arrives
        else if (wasRefused)
            renderDrop_->press(); // the render drop listens again
    }
    if (!frozen.isValid())
        return false;
    previewDeltaBeats_ = 0.0;
    previewRowDelta_ = 0;
    renderDrop_->end();
    return true;
}

// Option pressed or released mid-drag. Going to move, the originals ease from where they rest to where the drag now
// holds them (the ghosts fade out); going to copy, they ease back to their places (the ghosts fade in): the same tween
// a snapped step uses, so nothing pops and Reduce Motion lands at once. The pointer need not move.
void TimelineClipLaneArea::setCopyDrag(bool copy) {
    if (dragMode_ != DragMode::Move || copy == copyDrag_)
        return;
    if (doc_ == nullptr) {
        copyDrag_ = copy;
        return;
    }
    const auto before = dragRestRects();
    copyDrag_ = copy;
    copyGhostFade_->setShown(copy && !frozenDropTrack_.isValid());
    for (const auto& [id, rest] : dragRestRects()) {
        const auto was = before.find(id);
        if (was == before.end() || !isJump(was->second, rest))
            continue;
        noteGlide_[id] = synth::ClipNoteGlide::Shift;
        clipGlide_->retarget(id, clipGlide_->drawnAt(id, was->second), rest);
    }
    updateMoveCursor();
    refreshLimitHint();
    repaint();
}

// Moves the preview (stepDragPreview), then retargets the tween of every clip the drag shows moving whose resting
// rectangle jumped: it is drawn where it is drawn now (so a step mid-glide continues, never restarts from the line)
// and eases to the new rectangle. A move drag shifts its notes with the clip; an edge drag moves them the way the
// sizing rule does (Trim stays on its beats, Carry follows the left edge, Stretch scales). An Option copy-drag
// moves ghosts, not the clips, so nothing glides (until Option is let go, see setCopyDrag).
void TimelineClipLaneArea::updateDragPreviewFromLastPointer() {
    if (dragMode_ == DragMode::None || doc_ == nullptr)
        return;
    const auto before = dragRestRects();
    stepDragPreview();
    const auto noteGlide = dragMode_ == DragMode::Move ? synth::ClipNoteGlide::Shift : noteGlideFor(dragSizingMode());
    for (const auto& [id, rest] : dragRestRects()) {
        const auto was = before.find(id);
        if (was == before.end() || !isJump(was->second, rest))
            continue;
        noteGlide_[id] = noteGlide;
        clipGlide_->retarget(id, clipGlide_->drawnAt(id, was->second), rest);
    }
    refreshLimitHint();
}

} // namespace synth::ui
