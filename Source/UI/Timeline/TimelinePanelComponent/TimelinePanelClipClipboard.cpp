// TimelinePanelClipClipboard.cpp
//
// Clip clipboard: copy/paste/cut/duplicate/repeat/select-all for the clip selection.
// TimelinePanelComponent is declared in TimelinePanelComponent.h; sibling
// TimelinePanel*.cpp files in this directory hold the rest of the class.

#include "TimelinePanelComponent.h"
#include "UI/Timeline/TimelineBeatsPerBar.h"
#include "UI/Timeline/TimelineClipLaneArea/ClipRowView.h"

#include "AppUndoManager.h"
#include "UI/Timeline/SectionCapMessages.h"
#include "UI/Timeline/TakeLanes/TimelineTakeLanes.h"
#include "UI/Timeline/TrackFreezeUi.h"

namespace synth::ui {

//==============================================================================
// ---- Clip clipboard ----
//
// This panel owns the clipboard because it already owns the selection it copies from -- see
// MainComponent::resolveEditSurface()/perform(), which delegate here exactly the way GraphEditor
// owns its own module clipboard.

static synth::TrackId firstTrackOfKind(const synth::TimelineDoc& doc, synth::TrackKind kind) {
    for (const auto& track : doc.getTracks())
        if (track.kind == kind)
            return track.id;
    return {};
}

double TimelinePanelComponent::currentBeatsPerBarForPaste() const { return synth::ui::beatsPerBarFor(transport_); }

// Copies WHOLE clips: notes (each with its own muted flag), name, length, muted flag and every
// audio field (assetRef, gainDb, the two fades, sourceStartSeconds) -- see the header for the
// return-value contract.
bool TimelinePanelComponent::copySelectedClips() {
    if (doc_ == nullptr)
        return false;

    const auto selected = clipSelection_.getSelected(); // ascending id order
    if (selected.empty())
        return false;

    // Pass 1: the earliest selected clip's start — every captured entry is stored relative to it.
    bool haveEarliest = false;
    double earliestStart = 0.0;
    for (auto id : selected) {
        const auto* clip = doc_->getClip(id);
        if (clip == nullptr)
            continue;
        if (!haveEarliest || clip->startBeat < earliestStart) {
            earliestStart = clip->startBeat;
            haveEarliest = true;
        }
    }
    if (!haveEarliest)
        return false; // every selected id was stale

    // Pass 2: capture each clip relative to that start.
    std::vector<ClipboardClip> captured;
    for (auto id : selected) {
        const auto* clip = doc_->getClip(id);
        if (clip == nullptr)
            continue;
        ClipboardClip entry;
        entry.originalRow = doc_->getRowForClip(id);
        // The payload, not the source row, decides where this can be pasted — see
        // ClipboardClip::requiredKind.
        entry.requiredKind = clip->assetRef.isNotEmpty() ? synth::TrackKind::Audio : synth::TrackKind::Midi;
        entry.relativeStartBeat = clip->startBeat - earliestStart;
        entry.lengthBeats = clip->lengthBeats;
        entry.name = clip->name;
        entry.notes = clip->notes; // MidiNote copies carry each note's own muted flag
        entry.ccLanes = clip->ccLanes;
        entry.muted = clip->muted;
        entry.assetRef = clip->assetRef;
        entry.gainDb = clip->gainDb;
        entry.fadeInBeats = clip->fadeInBeats;
        entry.fadeOutBeats = clip->fadeOutBeats;
        entry.fadeInCurve = clip->fadeInCurve;
        entry.fadeOutCurve = clip->fadeOutCurve;
        entry.sourceStartSeconds = clip->sourceStartSeconds;
        entry.sourceBpm = clip->sourceBpm;
        entry.pitchSemitones = clip->pitchSemitones;
        entry.pickedLane = entry.originalRow.isLane() ? entry.originalRow.lane : clip->pickedLane;
        entry.stepsPerBar = clip->stepsPerBar;
        entry.drumStep = clip->drumStep;
        entry.swing = clip->swing;
        entry.humanise = clip->humanise;
        entry.variation = clip->variation;
        entry.swingStep = clip->swingStep;
        entry.humaniseStep = clip->humaniseStep;
        entry.drumStyle = clip->drumStyle;
        entry.drumRows = clip->drumRows;
        entry.mutedPitches = clip->mutedPitches;
        entry.soloPitches = clip->soloPitches;
        entry.scale = clip->scale;
        entry.scaleVisible = clip->scaleVisible;
        entry.noteRange = clip->noteRange;
        entry.stretchOrigin = clip->stretchOrigin;
        entry.humTake = clip->humTake;
        captured.push_back(std::move(entry));
    }
    if (captured.empty())
        return false;

    clipClipboard_ = std::move(captured);
    return true;
}

// Where a pasted clip lands. Clips copied from one row go to the row the keyboard is on, when that is a track or take
// lane that can play them. Otherwise the original row is used if it still exists AND still plays the clip's payload (an
// audio clip needs a TrackKind::Audio row, a MIDI clip a Midi one -- TimelineDoc::moveClipToTrack's rule), its track
// when only the lane is gone, then the doc's first track of the required kind; otherwise that clip is skipped. Pasting
// an audio clip onto a MIDI row would park an asset somewhere nothing will ever play it.
//
// Audio fields go back through setClipAsset/setClipGainDb/setClipFades rather than being written
// into the struct, so the clipboard's assetRef passes the SAME bundle-relative validation a loaded
// file's does -- a clipboard is only as trustworthy as whatever filled it. The position is snapped
// via the shared view-state snap and the transport's live time signature.
static std::vector<synth::ClipRow> pasteRows(const synth::TimelineDoc& doc,
                                             const std::vector<TimelineClipboardClip>& clips, synth::ClipRow focused) {
    const auto plays = [&doc](synth::ClipRow row, synth::TrackKind kind) {
        const auto* track = doc.getTrack(row.track);
        return track != nullptr && track->kind == kind;
    };
    const bool oneRow = std::all_of(clips.begin(), clips.end(), [&clips](const auto& entry) {
        return entry.originalRow == clips.front().originalRow;
    });
    std::vector<synth::ClipRow> rows;
    rows.reserve(clips.size());
    for (const auto& entry : clips) {
        const auto original = entry.originalRow;
        if (oneRow && plays(focused, entry.requiredKind))
            rows.push_back(focused);
        else if (plays(original, entry.requiredKind))
            rows.push_back(doc.getRowClips(original) != nullptr ? original : synth::ClipRow(original.track));
        else
            rows.push_back(firstTrackOfKind(doc, entry.requiredKind));
    }
    return rows;
}

bool TimelinePanelComponent::pasteClipsAtPlayhead(bool growSection) {
    if (doc_ == nullptr || clipClipboard_.empty())
        return false;

    double playheadBeat = 0.0;
    if (transport_ != nullptr)
        playheadBeat = transport_->getDisplaySnapshot().ppq;
    const double snappedPlayhead = viewState_.snapBeat(playheadBeat, currentBeatsPerBarForPaste());

    // Resolved ONCE, before the mutation: the target row for every entry, so the loop below does
    // no lookups against a doc it is halfway through mutating.
    auto targets = pasteRows(*doc_, clipClipboard_, focusedClipRow());
    for (const auto& target : targets)
        if (target.track.isValid() && TrackFreezeUi::refuseEdit(&freezeUi(), *doc_, target.track))
            return false; // a frozen track takes no pasted clips

    std::vector<synth::ClipId> newIds;
    bool trimmed = false;
    std::vector<synth::SectionGrowth> grown;
    auto mutate = [this, snappedPlayhead, growSection, &targets, &newIds, &trimmed, &grown] {
        if (growSection) {
            // Option: the section the paste lands in grows to hold every clip whole, in this same undo step.
            std::vector<std::pair<double, double>> spans;
            for (std::size_t i = 0; i < clipClipboard_.size(); ++i)
                if (targets[i].track.isValid() && !targets[i].isLane()) {
                    const double start = std::max(0.0, snappedPlayhead + clipClipboard_[i].relativeStartBeat);
                    spans.emplace_back(start, start + clipClipboard_[i].lengthBeats);
                }
            grown = doc_->growSectionsToFit(spans, currentBeatsPerBarForPaste(), clipLaneArea_.songTempo());
            if (grown.empty() && doc_->hasRefusal())
                return; // the section cannot grow now: the whole paste is refused
        }
        settleRows(*doc_, targets);
        for (std::size_t i = 0; i < clipClipboard_.size(); ++i) {
            const auto& entry = clipClipboard_[i];
            if (!targets[i].track.isValid())
                continue; // nowhere this clip could play — skip it rather than park it

            const double startBeat =
                synth::TimelineDoc::beatAfterGrowth(grown, std::max(0.0, snappedPlayhead + entry.relativeStartBeat));
            const auto newId = doc_->addClip(targets[i], startBeat, entry.lengthBeats, entry.name);
            if (!newId.isValid())
                continue;
            for (const auto& note : entry.notes)
                doc_->addNote(newId, note);
            for (const auto& lane : entry.ccLanes)
                doc_->setClipControllerLane(newId, lane.controller, lane.points);
            // Through the setters, not into the struct: setClipAsset is the gate that rejects an
            // assetRef that is not bundle-relative, and a clipboard is not a trusted source.
            if (entry.assetRef.isNotEmpty() || entry.sourceStartSeconds != 0.0)
                doc_->setClipAsset(newId, entry.assetRef, entry.sourceStartSeconds);
            doc_->setClipGainDb(newId, entry.gainDb);
            doc_->setClipFades(newId, entry.fadeInBeats, entry.fadeOutBeats);
            doc_->setClipFadeCurves(newId, entry.fadeInCurve, entry.fadeOutCurve);
            doc_->setClipMuted(newId, entry.muted);
            if (entry.stepsPerBar != synth::Clip::kDefaultStepsPerBar)
                doc_->setClipStepsPerBar(newId, entry.stepsPerBar);
            if (entry.drumStep.isSet())
                doc_->setClipDrumStep(newId, entry.drumStep);
            if (entry.swing != synth::Clip::kStraightSwing)
                doc_->setClipSwing(newId, entry.swing, entry.swingStep);
            if (entry.humanise != 0.0)
                doc_->setClipHumanise(newId, entry.humanise, entry.humaniseStep);
            if (entry.variation != 0.0)
                doc_->setClipVariation(newId, entry.variation);
            if (entry.drumStyle != synth::Clip::kNoDrumStyle)
                doc_->setClipDrumStyle(newId, entry.drumStyle);
            for (const auto& row : entry.drumRows) {
                doc_->setClipRowLength(newId, row.pitch, row.lengthSteps, row.lengthStep);
                doc_->setClipRowSwing(newId, row.pitch, row.swing, row.swingStep);
                doc_->setClipRowDensity(newId, row.pitch, row.density);
                doc_->setClipRowChance(newId, row.pitch, row.chance);
            }
            for (const int pitch : entry.mutedPitches)
                doc_->setClipPitchMuted(newId, pitch, true);
            for (const int pitch : entry.soloPitches)
                doc_->setClipPitchSoloed(newId, pitch, true);
            if (entry.scale.has_value() || entry.scaleVisible)
                doc_->setClipScale(newId, entry.scale, entry.scaleVisible);
            if (entry.noteRange.has_value())
                doc_->setClipNoteRange(newId, entry.noteRange);
            if (entry.stretchOrigin.has_value())
                doc_->setClipStretchOrigin(newId, entry.stretchOrigin);
            if (entry.humTake != nullptr)
                doc_->setClipHumTake(newId, entry.humTake);
            if (entry.sourceBpm > 0.0)
                doc_->setClipSourceBpm(newId, entry.sourceBpm);
            if (entry.pitchSemitones != 0.0)
                doc_->setClipPitchSemitones(newId, entry.pitchSemitones);
            if (entry.pickedLane.isValid() && !targets[i].isLane())
                doc_->setClipPickedLane(newId, entry.pickedLane);
            trimmed = doc_->capClipToPlacement(newId) || trimmed; // a paste never runs past its section's end
            newIds.push_back(newId);
        }
    };

    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    if (!grown.empty() && onShowMessage)
        onShowMessage(kSectionGrownForClipToast);
    else if (trimmed && onShowMessage)
        onShowMessage(kClipEndTrimmedBySectionToast);

    if (newIds.empty())
        return false;

    // The pasted clips become the selection, and a selection never coexists with a range (see
    // TimelineClipLaneRange.cpp) — so a paste made from the Range tool drops the range.
    for (const auto& target : targets)
        if (target.isLane())
            takeLanes().setExpanded(target.track, true); // what was pasted is on screen
    clipLaneArea_.showArrivedClips(newIds, newIds);
    return true;
}

// Duplicate is one repeat: the copies tile forward as ONE block after the selection's end. Calling
// duplicateClip per clip instead dropped each copy right after its OWN source, so selecting two
// adjacent clips put the first copy on top of the second original.
bool TimelinePanelComponent::duplicateSelectedClips() { return repeatSelectedClips(1); }

bool TimelinePanelComponent::canCutClips() const noexcept { return doc_ != nullptr && !clipSelection_.isEmpty(); }

bool TimelinePanelComponent::hasClipSelection() const noexcept { return !clipSelection_.isEmpty(); }

bool TimelinePanelComponent::cutSelectedClips() {
    for (const auto id : clipSelection_.getSelected())
        if (doc_ != nullptr && TrackFreezeUi::refuseClipEdit(&freezeUi(), *doc_, id))
            return false; // copying a frozen clip is harmless, cutting it is an edit
    // The copy half also validates (no doc / nothing selected / every id stale all fail there), so
    // nothing is deleted unless something was actually captured.
    if (!copySelectedClips())
        return false;

    const auto selected = clipSelection_.getSelected();
    auto mutate = [this, selected] {
        for (auto id : selected)
            doc_->removeClip(id);
    };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();

    clipSelection_.clear();
    clipLaneArea_.repaint();
    return true;
}

bool TimelinePanelComponent::selectAllClips() {
    if (doc_ == nullptr)
        return false;

    // On a take lane, that lane's clips; else everything the tracks hold (closed lanes and other takes stay out of it).
    std::vector<synth::ClipId> all;
    auto row = focusedClipRow();
    if (!row.isLane())
        row = doc_->getRowForClip(clipLaneArea_.getKeyboardClip());
    if (row.isLane()) {
        if (const auto* clips = doc_->getRowClips(row))
            for (const auto& clip : *clips)
                all.push_back(clip.id);
    } else {
        for (const auto& track : doc_->getTracks())
            for (const auto& clip : track.clips)
                all.push_back(clip.id);
    }
    if (all.empty())
        return false;

    clipLaneArea_.clearRange(); // a selection never coexists with a range
    clipSelection_.setSelection(all);
    clipLaneArea_.repaint();
    return true;
}

// The first copy starts one block-length after the selection's own start, so the copies tile
// forward without overlapping the source. The block length is the selection's span (max end - min
// start), not each clip's own length -- that is what keeps a multi-clip rhythm intact instead of
// collapsing it. duplicateClip + moveClipToTrack per copy -- see the header for the undo contract.
bool TimelinePanelComponent::repeatSelectedClips(int count) {
    if (doc_ == nullptr || count < 1)
        return false;

    // Snapshot the source geometry BEFORE mutating: every duplicate re-seats its track's clip
    // vector, so a Clip pointer (or a re-read of the selection) taken mid-loop would be stale.
    struct Source {
        synth::ClipId id;
        synth::ClipRow row;
        double startBeat = 0.0;
    };
    std::vector<Source> sources;
    bool haveSpan = false;
    double spanStart = 0.0, spanEnd = 0.0;
    for (auto id : clipSelection_.getSelected()) {
        const auto* clip = doc_->getClip(id);
        const auto row = doc_->getRowForClip(id);
        if (clip == nullptr)
            continue;
        if (TrackFreezeUi::refuseEdit(&freezeUi(), *doc_, row.track))
            return false; // a frozen track's clips are not repeated
        sources.push_back({id, row, clip->startBeat});
        const double end = clip->startBeat + clip->lengthBeats;
        spanStart = haveSpan ? std::min(spanStart, clip->startBeat) : clip->startBeat;
        spanEnd = haveSpan ? std::max(spanEnd, end) : end;
        haveSpan = true;
    }
    if (!haveSpan || !(spanEnd > spanStart))
        return false;

    const double blockLength = spanEnd - spanStart;

    std::vector<synth::ClipId> newIds;
    bool trimmed = false;
    auto mutate = [this, sources, blockLength, count, &newIds, &trimmed] {
        for (int repeat = 1; repeat <= count; ++repeat) {
            for (const auto& source : sources) {
                const auto dup = doc_->duplicateClip(source.id);
                if (!dup.isValid())
                    continue;
                // duplicateClip drops the copy one clip-length after its source; moving it to
                // (its own start + n block lengths) is what tiles the whole selection forward.
                // Same row by construction, so the kind check never engages.
                doc_->moveClipToTrack(dup, source.row, source.startBeat + (double)repeat * blockLength);
                trimmed = doc_->capClipToPlacement(dup) || trimmed;
                newIds.push_back(dup);
            }
        }
    };

    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    if (trimmed && onShowMessage)
        onShowMessage(kClipEndTrimmedBySectionToast);

    if (newIds.empty())
        return false;

    clipSelection_.setSelection(newIds);
    clipLaneArea_.repaint();
    return true;
}

//==============================================================================
// ---- Range clipboard ----
//
// A range copy fills the SAME clipClipboard_ a clip copy does, so paste (kind-aware target rows,
// snapping, the one undo step, the pasted clips ending up selected) is shared rather than written
// twice. Each entry is the part of a clip inside the range (TimelineDoc::clipToRange — notes
// clipped, an audio fragment's sourceStartSeconds advanced by what was cut off its left, a fade at
// a cut edge zeroed), and its relative start is measured from the RANGE start rather than from the
// earliest clip: leading empty space in the range is part of what was copied, so a paste lands
// the content where it sat inside the range.

bool TimelinePanelComponent::hasRangeSelection() const { return clipLaneArea_.getRangeSpan().has_value(); }

bool TimelinePanelComponent::copyRange() {
    if (doc_ == nullptr)
        return false;
    const auto span = clipLaneArea_.getRangeSpan();
    if (!span)
        return false;
    const auto song = clipLaneArea_.songTempo();

    std::vector<ClipboardClip> captured;
    for (const auto& row : span->rows()) {
        const auto* clips = doc_->getRowClips(row);
        if (clips == nullptr)
            continue;
        for (const auto& clip : *clips) {
            const auto fragment = synth::TimelineDoc::clipToRange(clip, span->startBeat, span->endBeat, song);
            if (!fragment)
                continue;
            ClipboardClip entry;
            entry.originalRow = row;
            entry.requiredKind = fragment->assetRef.isNotEmpty() ? synth::TrackKind::Audio : synth::TrackKind::Midi;
            entry.relativeStartBeat = fragment->startBeat - span->startBeat;
            entry.lengthBeats = fragment->lengthBeats;
            entry.name = fragment->name;
            entry.notes = fragment->notes;
            entry.ccLanes = fragment->ccLanes;
            entry.muted = fragment->muted;
            entry.assetRef = fragment->assetRef;
            entry.gainDb = fragment->gainDb;
            entry.fadeInBeats = fragment->fadeInBeats;
            entry.fadeOutBeats = fragment->fadeOutBeats;
            entry.fadeInCurve = fragment->fadeInCurve;
            entry.fadeOutCurve = fragment->fadeOutCurve;
            entry.sourceStartSeconds = fragment->sourceStartSeconds;
            entry.sourceBpm = fragment->sourceBpm;
            entry.pitchSemitones = fragment->pitchSemitones;
            entry.pickedLane = row.isLane() ? row.lane : fragment->pickedLane;
            entry.stepsPerBar = fragment->stepsPerBar;
            entry.drumStep = fragment->drumStep;
            entry.swing = fragment->swing;
            entry.humanise = fragment->humanise;
            entry.variation = fragment->variation;
            entry.swingStep = fragment->swingStep;
            entry.humaniseStep = fragment->humaniseStep;
            entry.drumStyle = fragment->drumStyle;
            entry.drumRows = fragment->drumRows;
            entry.mutedPitches = fragment->mutedPitches;
            entry.soloPitches = fragment->soloPitches;
            entry.scale = fragment->scale;
            entry.scaleVisible = fragment->scaleVisible;
            entry.noteRange = fragment->noteRange;
            entry.stretchOrigin = fragment->stretchOrigin;
            entry.humTake = fragment->humTake;
            captured.push_back(std::move(entry));
        }
    }
    if (captured.empty())
        return false; // a range over empty time copies nothing, and leaves the clipboard alone

    clipClipboard_ = std::move(captured);
    return true;
}

// The delete half is the lane area's own verb, so a cut and a Delete of the same range can never
// remove different things. applyRangeChoice records exactly one undo step; the clipboard (filled
// before it) survives an undo of the cut.
bool TimelinePanelComponent::cutRange() {
    if (!copyRange())
        return false;
    clipLaneArea_.applyRangeChoice(TimelineClipLaneArea::RangeChoice::Delete);
    return true;
}

} // namespace synth::ui
