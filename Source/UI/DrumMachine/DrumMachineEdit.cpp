// DrumMachineComponent: editing. Every user edit is ONE undo step through AppUndoManager::recordTimelineChange (or a
// direct call when there is no undo manager), and goes through TimelineDoc's mutators only.

#include "DrumMachineComponent.h"
#include "UI/Layout/HearNotes.h"

#include "AppUndoManager.h"
#include "DrumMachineDraft.h"
#include "DrumPatternHost.h"
#include "Transport/TransportService.h"
#include "UI/Timeline/TrackFreezeUi.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

// Rebuilds the cell index from the clip. Cells that appeared or vanished since the last build grow in or shrink out
// (beginHitMotion), unless `animate` is false. When the grid's resolution changed every cell moved, but the notes did
// not: their blocks slide to their places in the new cells (glideBlocks); so do they when a time-signature change
// moves the bar lines the cells start at. Only a cell of notes the old grid did not
// hold grows in, and only a cell of notes that are gone shrinks out at its old place (startLeavingHits).
void DrumMachineComponent::rebuildCells(bool animate) {
    auto previous = std::move(cells_);
    const auto previousCells = std::move(shownCells_);
    cells_.clear();
    const auto* c = clip();
    shownCells_ = cellGrid();
    shownTempoMapRevision_ = transport_ != nullptr ? transport_->getTempoMapRevision() : 0;
    if (c != nullptr)
        cells_ = drumgrid::buildCellIndex(*c, shownCells_, beatsPerBar());
    const bool sameGrid = previousCells.sameCells(shownCells_) && !followsNotes_;
    const bool stagger = staggerNext_ && !prefersReducedMotion();
    leavingHits_.clear();
    gridChanged_ = !sameGrid;
    if (!animate || !sameGrid)
        hitMotions_.clear(); // its keys were steps of the old grid
    if (!animate) {
        velocityTween_.clear();
        blockTween_.clear();
        return;
    }
    glideBlocks(previous, previousCells);
    if (!sameGrid && !followsNotes_)
        startGridFade(previous, previousCells);
    const auto before = sameGrid ? std::unordered_set<std::int64_t>() : drumgrid::noteIds(previous);
    const auto isNew = [&](drumgrid::CellKey key, const drumgrid::CellHits& hits) {
        return sameGrid ? previous.count(key) == 0 : !drumgrid::holdsAny(hits, before);
    };
    for (const auto& [key, hits] : cells_)
        if (isNew(key, hits) && settledKeys_.count(key) == 0)
            beginHitMotion(key, true, hits,
                           stagger ? std::min(kMaxStaggerMs, kStaggerMsPerColumn * static_cast<double>(key % 1000000))
                                   : 0.0);
    if (!sameGrid) {
        startLeavingHits(previous, previousCells);
        return;
    }
    for (const auto& [key, hits] : previous)
        if (cells_.count(key) == 0 && settledKeys_.count(key) == 0)
            beginHitMotion(key, false, hits);
}

// A cell past its drum's end (a ghost repeat) takes no edits; notes stored there stay hidden until the drum is
// lengthened.
bool DrumMachineComponent::isPastRowEnd(int pitch, int step) const {
    const int length = getRowLength(pitch);
    return length > 0 && step >= length;
}

void DrumMachineComponent::hearEdit(int pitch, int velocity) {
    if (hearNotes_->shouldHear())
        audition(pitch, velocity);
}

void DrumMachineComponent::audition(int pitch, int velocity) {
    if (!onAuditionNote)
        return;
    const float v = static_cast<float>(velocity) / 127.0f;
    onAuditionNote(pitch, v, true);
    onAuditionNote(pitch, v, false);
}

// A click on an empty cell: one note at the cell's start, as long as the cell.
void DrumMachineComponent::addHit(int pitch, int step, int velocity) {
    if (clip() == nullptr || step < 0 || isPastRowEnd(pitch, step))
        return;
    synth::MidiNote note;
    note.startBeat = cellGrid().start(step);
    note.lengthBeats = cellGrid().length(step);
    note.pitch = pitch;
    note.velocity = juce::jlimit(1, 127, velocity);
    record([this, note](synth::ClipId id) { doc_->addNote(id, note); });
    hearEdit(pitch, note.velocity);
    refreshFromDoc();
}

void DrumMachineComponent::removeHits(int pitch, int step) {
    if (isPastRowEnd(pitch, step))
        return;
    const auto it = cells_.find(drumgrid::cellKey(pitch, step));
    if (it == cells_.end())
        return;
    const auto ids = it->second.ids;
    record([this, ids](synth::ClipId) {
        for (const auto id : ids)
            doc_->removeNote(id);
    });
    refreshFromDoc();
}

// Sets the loudest hit of the cell; the others move by the same amount, and all stop when the first reaches 1 or 127.
void DrumMachineComponent::setCellVelocity(int pitch, int step, int velocity) {
    if (isPastRowEnd(pitch, step))
        return;
    const auto it = cells_.find(drumgrid::cellKey(pitch, step));
    if (it == cells_.end())
        return;
    const auto hits = it->second;
    if (drumgrid::reachableLoudest(hits, velocity) == hits.velocity) {
        repaint();
        return; // nothing can move, so there is no step to undo
    }
    record(
        [this, hits, velocity](synth::ClipId) { applyDrumLaneValue(*doc_, DrumLaneKind::Loudness, hits, velocity); });
    refreshFromDoc();
}

// Accent is velocity >= drumgrid::kAccentThreshold, read from the cell's loudest hit: with one it toggles down to the
// normal loudness, without one up to the accent, and the cell's other hits move by the same amount. A second toggle
// therefore gives back a cell whose loudest hit had the normal loudness. In an accented cell that also holds a very
// quiet hit, that one can reach 1 before the loudest is below the threshold; the accent then stays.
void DrumMachineComponent::toggleAccent(int pitch, int step) {
    const auto it = cells_.find(drumgrid::cellKey(pitch, step));
    if (it == cells_.end())
        return;
    setCellVelocity(pitch, step, it->second.accent() ? drumgrid::kNewHitVelocity : drumgrid::kAccentVelocity);
}

void DrumMachineComponent::toggleHit(int pitch, int step, bool accent) {
    const bool occupied = cells_.count(drumgrid::cellKey(pitch, step)) > 0;
    if (!occupied)
        addHit(pitch, step, accent ? drumgrid::kAccentVelocity : drumgrid::kNewHitVelocity);
    else if (accent)
        toggleAccent(pitch, step);
    else
        removeHits(pitch, step);
}

void DrumMachineComponent::setDrumStep(const juce::String& name) {
    synth::DrumStep step;
    if (clip() == nullptr || !synth::DrumStep::fromName(name, step))
        return;
    capturePatternGrid();
    recordSetting([step](synth::TimelineDoc& d, synth::ClipId id) { d.setClipDrumStep(id, step); });
}

void DrumMachineComponent::setMuted(int pitch, bool muted) {
    if (clip() == nullptr)
        return;
    recordSetting([pitch, muted](synth::TimelineDoc& d, synth::ClipId id) { d.setClipPitchMuted(id, pitch, muted); });
}

void DrumMachineComponent::setSoloed(int pitch, bool soloed) {
    if (clip() == nullptr)
        return;
    recordSetting(
        [pitch, soloed](synth::TimelineDoc& d, synth::ClipId id) { d.setClipPitchSoloed(id, pitch, soloed); });
}

// The clip is made and the edit applied inside one undo step; listeners hear the two as one change, so no refresh ever
// sees the clip without its hits.
void DrumMachineComponent::record(const std::function<void(synth::ClipId)>& mutation, bool outlineChange) {
    if (doc_ == nullptr)
        return;
    ownEditPending_ = !outlineChange;
    const bool creating = isDraft();
    const auto run = [this, &mutation, creating] {
        if (!creating) {
            mutation(clipId_);
            return;
        }
        const synth::TimelineDoc::NotificationBatch batch(*doc_);
        if (const auto id = draft_->createIn(*doc_); id.isValid()) {
            clipId_ = id;
            mutation(id);
        }
    };
    if (host_ != nullptr)
        host_->record(run); // a card's scratch document never reaches the undo history itself
    else if (undoManager_ != nullptr)
        undoManager_->recordTimelineChange(*doc_, run);
    else
        run();
    if (creating && clipId_.isValid() && onClipCreated)
        onClipCreated(clipId_);
}

// A setting of the grid: on the empty one it stays with the draft (nothing in the song, no undo step).
void DrumMachineComponent::recordSetting(const std::function<void(synth::TimelineDoc&, synth::ClipId)>& setting) {
    if (isDraft())
        setting(draft_->doc(), draft_->id());
    else
        record([this, &setting](synth::ClipId id) { setting(*doc_, id); });
    refreshFromDoc();
}

// Called first by every refresh: undo takes the grid from its clip back to empty, redo back onto the clip, and an
// empty grid follows the clips and the meter around its bar. False when the grid closed.
bool DrumMachineComponent::followDraft(bool restored) {
    if (draft_ == nullptr)
        return true;
    if (clipId_.isValid()) {
        if (doc_->getClip(clipId_) != nullptr || !restored || draft_->born() != clipId_) {
            draft_->seenReplaceCount = doc_->getReplaceCount();
            return true; // the clip is there, or it went some other way: the caller closes
        }
        stopClipPreview();
        endGesture(false);
        clipId_ = {};
        draft_->seenReplaceCount = doc_->getReplaceCount();
    }
    if (restored && draft_->holdsBornClip(*doc_)) {
        clipId_ = draft_->born();
        draft_->seenReplaceCount = doc_->getReplaceCount();
        return true;
    }
    const bool loaded = !restored && doc_->getReplaceCount() != draft_->seenReplaceCount;
    draft_->seenReplaceCount = doc_->getReplaceCount();
    const double start = draft_->clip().startBeat;
    const double length = draft_->clip().lengthBeats;
    if (loaded || TrackFreezeUi::isTrackFrozenForUi(*doc_, draft_->track()) ||
        !draft_->fit(*doc_, transport_ != nullptr ? transport_->getTempoMap() : synth::TempoMapData())) {
        requestClose();
        return false;
    }
    if (start != draft_->clip().startBeat || length != draft_->clip().lengthBeats)
        endGesture(false); // its cells were the old ones
    return true;
}

} // namespace synth::ui
