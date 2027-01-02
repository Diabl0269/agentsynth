// TimelineClipLaneArea -- an undo or redo, a section edit or a repeat stamp that moves or trims clips: each is drawn
// gliding from where it was to its new place (KeyedRectTween, keyed by clip id), the doc geometry final at once. The
// class is declared in TimelineClipLaneArea.h.

#include "AppUndoManager.h"
#include "ClipFadeGainHandles.h"
#include "Timeline/ClipSourceTime.h"
#include "TimelineClipLaneArea.h"
#include "UI/Layout/KeyGlide/KeyedTween.h"
#include "UI/Layout/KeyGlide/RestoreWatch.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipColourGlide.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipLaneEnterExit.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"

namespace synth::ui {

juce::Rectangle<int> TimelineClipLaneArea::drawnClipRect(synth::ClipId id, juce::Rectangle<int> resting) const {
    if (!clipGlide_->isAnimating())
        return resting;
    const auto drawn = clipGlide_->drawnAt(id.value, resting.toFloat()).toNearestInt();
    return drawn.withWidth(std::max(drawn.getWidth(), 1));
}

// Where the clip rests right now: its place in the document, or the live drag's preview of it.
juce::Rectangle<int> TimelineClipLaneArea::getDrawnClipRectForTest(synth::ClipId id) const {
    if (doc_ == nullptr)
        return {};
    const auto layout = getRowLayout();
    for (const auto& row : clipRows(layout))
        for (const auto& clip : *row.clips)
            if (clip.id == id) {
                const auto geometry = effectiveGeometryFor(clip);
                return drawnClipRect(id, computeClipRect(viewState_, layout, effectiveRowFor(id, row.ref, layout),
                                                         geometry.start, geometry.length));
            }
    return {};
}

double TimelineClipLaneArea::glidedNoteX(synth::ClipId id, double restingX, juce::Rectangle<int> restingRect) const {
    if (!clipGlide_->isAnimating())
        return restingX;
    const auto mode = noteGlide_.find(id.value);
    if (mode == noteGlide_.end())
        return restingX;
    const auto rest = restingRect.toFloat();
    const auto drawn = clipGlide_->drawnAt(id.value, rest);
    return synth::glidedNoteX(mode->second, restingX, rest.getX(), rest.getWidth(), drawn.getX(), drawn.getWidth());
}

// The notes are the ones painted: a live edge drag shows the notes the drop will leave (resizePreviewFor).
double TimelineClipLaneArea::getDrawnNoteXForTest(synth::ClipId id, int index) const {
    if (doc_ == nullptr)
        return 0.0;
    const auto layout = getRowLayout();
    for (const auto& row : clipRows(layout))
        for (const auto& clip : *row.clips) {
            if (clip.id != id)
                continue;
            const auto geometry = effectiveGeometryFor(clip);
            const auto rest = computeClipRect(viewState_, layout, effectiveRowFor(id, row.ref, layout), geometry.start,
                                              geometry.length);
            const auto preview = resizePreviewFor(clip);
            const auto& notes = preview ? preview->notes : enterExit_->notesToDraw(clip, clipGlide_->isAnimating());
            if (index < 0 || index >= (int)notes.size())
                return 0.0;
            return glidedNoteX(id, viewState_.beatToX(geometry.start + notes[(size_t)index].startBeat), rest);
        }
    return 0.0;
}

// An edit that is not a restore lands at once, so the clips an import or a paste adds are grown here, on the same tween
// an undo's returning clips use (Reduce Motion: a fade; Animations Off: at once).
void TimelineClipLaneArea::showArrivedClips(const std::vector<synth::ClipId>& added,
                                            const std::vector<synth::ClipId>& growing) {
    if (doc_ == nullptr)
        return;
    refreshFromDoc();
    const auto layout = getRowLayout();
    for (const auto& row : clipRows(layout))
        for (const auto& clip : *row.clips) {
            if ((int)growing.size() > ClipLaneEnterExit::kMaxEnterExit ||
                std::find(growing.begin(), growing.end(), clip.id) == growing.end())
                continue;
            const auto to = computeClipRect(viewState_, layout, row.ref, clip.startBeat, clip.lengthBeats).toFloat();
            noteGlide_[clip.id.value] = synth::ClipNoteGlide::Scale;
            clipGlide_->retarget(clip.id.value, to.withWidth(0.0f), to, true, KeyedRectTween::kMs);
        }
    clearRange(); // a selection never coexists with a range
    selection_.setSelection(added);
    repaint();
}

void TimelineClipLaneArea::setChannelLinkSurface(TrackChannelLinkSurface* link) noexcept { clipColours_->link = link; }

// A clip's body colour as drawn now: its track's, dimmed by the drawn-muted rule, along its glide. The audio clip
// editor paints through it too, so both show one colour and one fade.
juce::Colour TimelineClipLaneArea::drawnClipColour(const synth::Track& track, int trackIndex,
                                                   const synth::Clip& clip) const {
    return clipColours_->glide.drawn(
        clip.id.value, drawnTrackColour(track, trackIndex, clipColours_->muteStates.clipMuted(track.id, clip)));
}

void TimelineClipLaneArea::setRowsMovingByKey(bool on) { enterExit_->setRowsMovingByKey(on); }

// Runs at the end of every refresh from the doc. A restore (see RestoreWatch), a finished section edit (move, place,
// delete with its bars), a repeat stamp and a move key on the track rows glide the clips they changed
// (glideChangedClips); any other change lands at once. A refresh between the steps of a section edit keeps the last
// sync, so the edit's last step is compared with the state before its first and a moved clip glides instead of leaving
// and coming back. A removal shrinks away whatever caused it (exitRemovedClips).
void TimelineClipLaneArea::glideRestoredClips() {
    if (!clipGlide_->isAnimating())
        enterExit_->dropTrimmedNotes(); // the edges landed: a later glide must not bring old notes back
    bool restored = false;
    if (undoManager_ != watchedUndo_) {
        watchedUndo_ = undoManager_;
        restoreWatch_ = std::make_unique<RestoreWatch>(undoManager_ != nullptr ? undoManager_->getRestoreSerial() : 0);
    } else if (undoManager_ != nullptr) {
        restored = restoreWatch_->take(undoManager_->isRestoring(), undoManager_->getRestoreSerial());
    }
    if (doc_ != nullptr) { // before the section-edit bookkeeping below, which may return early
        clipColours_->sync(*doc_, restored, {secondsPerBeat(), songTempo().map});
        handles_->syncGlide();
    }
    const auto change = doc_ != nullptr ? enterExit_->classify(*doc_, restored) : ClipLaneChange{};
    if (change.intermediate)
        return;

    std::map<std::int64_t, ClipPlace> now;
    std::map<std::int64_t, std::vector<synth::ClipNoteStart>> noteStartsNow;
    if (doc_ != nullptr) {
        for (const auto& row : everyClipRowOf(*doc_)) // the shut lanes' too, or a restore would drop their selection
            for (const auto& clip : *row.clips) {
                now[clip.id.value] = {clip.startBeat, clip.lengthBeats, row.ref};
                noteStartsNow[clip.id.value] = synth::clipNoteStarts(clip.notes);
            }
    }
    const auto layout = getRowLayout();
    for (const auto& [id, place] : clipPlaces_)
        if (now.find(id) == now.end()) {
            if (clipGlide_->isAnimating()) { // a clip leaving mid-grow shrinks from the size it is drawn at
                const auto rest = computeClipRect(viewState_, layout, place.row, place.start, place.length).toFloat();
                if (rest.getWidth() > 0.0f)
                    enterExit_->noteLeavingScale(id, clipGlide_->drawnAt(id, rest).getWidth() / rest.getWidth());
            }
            clipGlide_->erase(id);
        }
    enterExit_->dropReturned([&](std::int64_t id) { return now.find(id) != now.end(); });
    if (restored) {
        // A selected clip that is still there stays selected: a redo of a split brings back the right half with a
        // new id while the left half, which keeps the old one, is the selection. Only when nothing selected is left
        // are the clips the restore put back selected, as the lane's dots are (an undo of a delete).
        std::vector<synth::ClipId> alive;
        for (const auto& [id, place] : now)
            alive.push_back(synth::ClipId{id});
        selection_.retainOnly(alive);
        if (selection_.isEmpty()) {
            std::vector<synth::ClipId> returned;
            for (const auto& [id, place] : now)
                if (clipPlaces_.find(id) == clipPlaces_.end())
                    returned.push_back(synth::ClipId{id});
            selectReturnedClips(returned);
        }
    }

    if (change.replaced && !change.restored)
        enterExit_->dropExits(); // a load: the old song's clips do not linger over the new one
    if (change.animates)
        glideChangedClips(change, now, noteStartsNow);
    else if (doc_ != nullptr && !change.replaced) {
        enterExit_->coverSplitClips(*doc_, [&](const synth::Clip& clip, RowRef row) {
            return computeClipRect(viewState_, layout, row, clip.startBeat, clip.lengthBeats);
        });
        exitRemovedClips(now);
    }
    std::erase_if(noteGlide_, [&](const auto& kv) { return now.find(kv.first) == now.end(); });
    clipPlaces_ = std::move(now);
    clipNoteStarts_ = std::move(noteStartsNow);
    if (doc_ != nullptr)
        enterExit_->remember(*doc_);
}

} // namespace synth::ui
