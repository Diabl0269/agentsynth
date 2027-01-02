// Concern: clips, including their audio (streamed-asset) fields.
#include "Timeline/ClipPitch.h"
#include "Timeline/ClipSourceTime.h"
#include "Timeline/ControllerLanes.h"
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"

#include <algorithm>
#include <cmath>
#include <iterator>

namespace synth {

using namespace detail;

// ---------------------------------------------------------------------- clips --

ClipId TimelineDoc::addClip(ClipRow row, double startBeat, double lengthBeats, const juce::String& name) {
    const auto* track = findTrack(row.track);
    auto* list = editableRow(row);
    if (list == nullptr || track->kind == TrackKind::Folder) // no clips on a folder or a frozen track
        return {};
    if (!isFiniteAtOrAfterZero(startBeat) || !isFinitePositive(lengthBeats))
        return {};
    if (static_cast<int>(list->size()) >= kMaxClipsPerTrack)
        return {};

    return applyMutation([&] {
        Clip clip;
        clip.id = ClipId{nextClipId++};
        clip.name = name;
        clip.startBeat = startBeat;
        clip.lengthBeats = lengthBeats;
        const auto pos = std::lower_bound(list->begin(), list->end(), clip, clipLess);
        return list->insert(pos, std::move(clip))->id;
    });
}

bool TimelineDoc::removeClip(ClipId id) {
    std::vector<Clip>* owner = nullptr;
    auto* clip = findClip(id, &owner);
    if (clip == nullptr)
        return false;

    return applyMutation([&] {
        owner->erase(owner->begin() + (clip - owner->data()));
        return true;
    });
}

bool TimelineDoc::moveClip(ClipId id, double newStartBeat) {
    if (!isFiniteAtOrAfterZero(newStartBeat))
        return false;
    std::vector<Clip>* owner = nullptr;
    auto* clip = findClip(id, &owner);
    if (clip == nullptr)
        return false;
    if (clip->startBeat == newStartBeat)
        return true;

    return applyMutation([&] {
        // Lift the clip out and re-insert it at its new sorted position; notes ride along
        // untouched because they're stored clip-relative.
        const auto index = clip - owner->data();
        Clip moved = std::move(*clip);
        moved.startBeat = newStartBeat;
        owner->erase(owner->begin() + index);
        const auto pos = std::lower_bound(owner->begin(), owner->end(), moved, clipLess);
        owner->insert(pos, std::move(moved));
        return true;
    });
}

// The kind check is stricter than the rest of the model on purpose. The model tolerates a stray note on an audio track
// (it is inert), but a drag is the one moment the user says which row a clip belongs to, so refusing the drop beats
// parking the clip somewhere it never makes a sound.
bool TimelineDoc::moveClipToTrack(ClipId id, ClipRow destRow, double newStartBeat) {
    if (!isFiniteAtOrAfterZero(newStartBeat))
        return false;
    std::vector<Clip>* owner = nullptr;
    auto* clip = findClip(id, &owner);
    if (clip == nullptr)
        return false;
    auto* dest = editableRow(destRow);
    if (dest == nullptr)
        return false;

    // Dropping a clip back on its own row IS moveClip — including its no-op case, and including
    // the fact that it applies no kind check. An in-place drag must never fail on data the model
    // already tolerates (a note left on an audio track, an assetRef left on a MIDI clip).
    if (dest == owner)
        return moveClip(id, newStartBeat);

    // Another row only: the clip's payload has to match what the destination plays.
    const bool carriesAsset = clip->assetRef.isNotEmpty();
    if (findTrack(destRow.track)->kind != (carriesAsset ? TrackKind::Audio : TrackKind::Midi))
        return false;
    // The DESTINATION's cap, because that is the vector the clip ends up in — the same check
    // addClip makes before growing a track.
    if (static_cast<int>(dest->size()) >= kMaxClipsPerTrack)
        return false;

    const auto sourceRow = getRowForClip(id);
    return applyMutation([&] {
        // Same lift-and-re-insert as moveClip, just landing in a different row's vector. `dest`
        // is another vector, which erasing from `owner` cannot invalidate, and notes ride
        // along untouched because they're stored clip-relative.
        const auto index = clip - owner->data();
        Clip moved = std::move(*clip);
        moved.startBeat = newStartBeat;
        // A take dragged onto a track remembers its lane; a clip on a lane has none of its own to remember.
        if (sourceRow.isLane() || destRow.isLane())
            moved.pickedLane = destRow.isLane() ? TakeLaneId{} : sourceRow.lane;
        owner->erase(owner->begin() + index);
        const auto pos = std::lower_bound(dest->begin(), dest->end(), moved, clipLess);
        dest->insert(pos, std::move(moved));
        return true;
    });
}

bool TimelineDoc::resizeClip(ClipId id, double newLengthBeats) {
    if (!isFinitePositive(newLengthBeats))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->lengthBeats == newLengthBeats)
        return true;

    return applyMutation([&] {
        clip->lengthBeats = newLengthBeats; // length doesn't participate in the clip ordering
        syncLinkedClips(*clip);             // a linked clip's length is shared content
        return true;
    });
}

bool TimelineDoc::setClipName(ClipId id, const juce::String& name) {
    // Trimmed-then-rejected rather than trimmed-then-stored-blank: an empty title is
    // indistinguishable from a broken lane, and the inline rename editor's escape path is a cancel.
    // No length cap and nothing else sanitised — setTrackName applies neither, and the two must not
    // disagree about what a legal name is.
    const juce::String trimmed = name.trim();
    if (trimmed.isEmpty())
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->name == trimmed)
        return true; // already there: no revision bump, no notification

    return applyMutation([&] {
        clip->name = trimmed;
        return true;
    });
}

bool TimelineDoc::setClipMuted(ClipId id, bool muted) {
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->muted == muted)
        return true;

    return applyMutation([&] {
        clip->muted = muted;
        return true;
    });
}

bool TimelineDoc::setClipStepsPerBar(ClipId id, int stepsPerBar) {
    if (!Clip::isValidStepsPerBar(stepsPerBar))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->stepsPerBar == stepsPerBar && !clip->drumStep.isSet())
        return true;

    return applyMutation([&] {
        clip->stepsPerBar = stepsPerBar;
        clip->drumStep = {};
        syncLinkedClips(*clip); // the drum grid's resolution is shared content
        return true;
    });
}

bool TimelineDoc::setClipDrumStep(ClipId id, DrumStep step) {
    if (!step.isSet() || !DrumStep::isValid(step))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->drumStep == step)
        return true;

    return applyMutation([&] {
        clip->drumStep = step;
        clip->stepsPerBar = Clip::kDefaultStepsPerBar;
        syncLinkedClips(*clip);
        return true;
    });
}

bool TimelineDoc::setClipSwing(ClipId id, double swing, OwnStep step) {
    if (!std::isfinite(swing) || !Clip::isValidSwing(swing))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    step = settledStep(step, swing != Clip::kStraightSwing, *clip);
    if (clip->swing == swing && clip->swingStep == step)
        return true;

    return applyMutation([&] {
        clip->swing = swing;
        clip->swingStep = step;
        syncLinkedClips(*clip); // swing is shared content, like the grid's resolution
        return true;
    });
}

bool TimelineDoc::setClipHumanise(ClipId id, double amount, OwnStep step) {
    if (!std::isfinite(amount) || !Clip::isValidHumanise(amount))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    step = settledStep(step, amount > 0.0, *clip);
    if (clip->humanise == amount && clip->humaniseStep == step)
        return true;

    return applyMutation([&] {
        clip->humanise = amount;
        clip->humaniseStep = step;
        syncLinkedClips(*clip);
        return true;
    });
}

bool TimelineDoc::setClipDrumStyle(ClipId id, int style) {
    if (!Clip::isValidDrumStyle(style))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->drumStyle == style)
        return true;

    return applyMutation([&] {
        clip->drumStyle = style;
        syncLinkedClips(*clip);
        return true;
    });
}

namespace {
// The drum row for `pitch`, inserted in pitch order when missing (a fresh row follows the clip).
Clip::DrumRow& drumRowFor(Clip& clip, int pitch) {
    auto it = std::lower_bound(clip.drumRows.begin(), clip.drumRows.end(), pitch,
                               [](const Clip::DrumRow& row, int p) { return row.pitch < p; });
    if (it == clip.drumRows.end() || it->pitch != pitch) {
        Clip::DrumRow row;
        row.pitch = pitch;
        it = clip.drumRows.insert(it, row);
    }
    return *it;
}

// Drops the entry for `pitch` once all of its settings are back to following the clip.
void pruneDrumRow(Clip& clip, int pitch) {
    const auto it = std::find_if(clip.drumRows.begin(), clip.drumRows.end(),
                                 [pitch](const Clip::DrumRow& row) { return row.pitch == pitch; });
    if (it != clip.drumRows.end() && it->followsClip())
        clip.drumRows.erase(it);
}
} // namespace

bool TimelineDoc::setClipRowLength(ClipId id, int pitch, int lengthSteps, OwnStep step) {
    if (pitch < 0 || pitch > 127 || !Clip::isValidRowLength(lengthSteps))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    const auto it = std::find_if(clip->drumRows.begin(), clip->drumRows.end(),
                                 [pitch](const Clip::DrumRow& row) { return row.pitch == pitch; });
    step = settledStep(step, lengthSteps != 0, *clip);
    const auto row = it == clip->drumRows.end() ? Clip::DrumRow{} : *it;
    if (row.lengthSteps == lengthSteps && row.lengthStep == step)
        return true;

    return applyMutation([&] {
        auto& edited = drumRowFor(*clip, pitch);
        edited.lengthSteps = lengthSteps;
        edited.lengthStep = step;
        pruneDrumRow(*clip, pitch);
        syncLinkedClips(*clip);
        return true;
    });
}

bool TimelineDoc::setClipRowSwing(ClipId id, int pitch, double swing, OwnStep step) {
    if (pitch < 0 || pitch > 127 || !std::isfinite(swing))
        return false;
    if (swing >= 0.0 && !Clip::isValidSwing(swing))
        return false;
    if (swing < 0.0)
        swing = -1.0;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    const auto it = std::find_if(clip->drumRows.begin(), clip->drumRows.end(),
                                 [pitch](const Clip::DrumRow& row) { return row.pitch == pitch; });
    step = settledStep(step, swing >= 0.0, *clip);
    const auto row = it == clip->drumRows.end() ? Clip::DrumRow{} : *it;
    if (row.swing == swing && row.swingStep == step)
        return true;

    return applyMutation([&] {
        auto& edited = drumRowFor(*clip, pitch);
        edited.swing = swing;
        edited.swingStep = step;
        pruneDrumRow(*clip, pitch);
        syncLinkedClips(*clip);
        return true;
    });
}

// Shared by the two shares of a drum row: `field` of `pitch` becomes `share`.
bool TimelineDoc::setClipRowShare(ClipId id, int pitch, double share, double Clip::DrumRow::* field) {
    if (pitch < 0 || pitch > 127 || !std::isfinite(share) || !Clip::isValidShare(share))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    const auto it = std::find_if(clip->drumRows.begin(), clip->drumRows.end(),
                                 [pitch](const Clip::DrumRow& row) { return row.pitch == pitch; });
    if ((it == clip->drumRows.end() ? Clip::DrumRow{} : *it).*field == share)
        return true;

    return applyMutation([&] {
        drumRowFor(*clip, pitch).*field = share;
        pruneDrumRow(*clip, pitch);
        syncLinkedClips(*clip);
        return true;
    });
}

bool TimelineDoc::setClipRowDensity(ClipId id, int pitch, double density) {
    return setClipRowShare(id, pitch, density, &Clip::DrumRow::density);
}

bool TimelineDoc::setClipRowChance(ClipId id, int pitch, double chance) {
    return setClipRowShare(id, pitch, chance, &Clip::DrumRow::chance);
}

bool TimelineDoc::setClipVariation(ClipId id, double variation) {
    if (!std::isfinite(variation) || !Clip::isValidShare(variation))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->variation == variation)
        return true;

    return applyMutation([&] {
        clip->variation = variation;
        syncLinkedClips(*clip);
        return true;
    });
}

bool TimelineDoc::setClipScale(ClipId id, std::optional<synth::MusicalScale> scale, bool visible) {
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    scale = normaliseClipScale(scale);
    if (clip->scale == scale && clip->scaleVisible == visible)
        return true;

    // Not synced across a link group: the scale is how one piano roll views the clip, not its content.
    return applyMutation([&] {
        clip->scale = scale;
        clip->scaleVisible = visible;
        return true;
    });
}

// Clamped to 0..127 and swapped if reversed; nullopt clears it. Not synced across a link group, like the scale.
bool TimelineDoc::setClipNoteRange(ClipId id, std::optional<std::pair<int, int>> range) {
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    range = detail::normaliseNoteRange(range);
    if (clip->noteRange == range)
        return true;
    return applyMutation([&] {
        clip->noteRange = range;
        return true;
    });
}

namespace {
// Adds or removes `pitch` in a sorted, unique list. Returns false when nothing changed.
bool setPitchMembership(std::vector<int>& list, int pitch, bool member) {
    const auto it = std::lower_bound(list.begin(), list.end(), pitch);
    const bool present = it != list.end() && *it == pitch;
    if (present == member)
        return false;
    if (member)
        list.insert(it, pitch);
    else
        list.erase(it);
    return true;
}
} // namespace

bool TimelineDoc::setClipPitchMuted(ClipId id, int pitch, bool muted) {
    if (pitch < 0 || pitch > 127)
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    const bool present = std::binary_search(clip->mutedPitches.begin(), clip->mutedPitches.end(), pitch);
    if (present == muted)
        return true;

    return applyMutation([&] {
        const bool changed = setPitchMembership(clip->mutedPitches, pitch, muted);
        syncLinkedClips(*clip);
        return changed;
    });
}

bool TimelineDoc::setClipPitchSoloed(ClipId id, int pitch, bool soloed) {
    if (pitch < 0 || pitch > 127)
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    const bool present = std::binary_search(clip->soloPitches.begin(), clip->soloPitches.end(), pitch);
    if (present == soloed)
        return true;

    return applyMutation([&] {
        const bool changed = setPitchMembership(clip->soloPitches, pitch, soloed);
        syncLinkedClips(*clip);
        return changed;
    });
}

std::pair<ClipId, ClipId> TimelineDoc::splitClip(ClipId id, double atBeat) {
    return splitClipImpl(id, atBeat, nullptr);
}

// A null `song` is splitClip's documented behaviour: the right half's sourceStartSeconds is
// COPIED UNCHANGED, because converting `atBeat` to seconds needs a tempo and this document has
// none by design (see the class comment). With one (splitClipAtTempo) an audio right half starts
// reading exactly where the left half stopped, through any tempo change.
std::pair<ClipId, ClipId> TimelineDoc::splitClipImpl(ClipId id, double atBeat, const SongTempo* song) {
    std::vector<Clip>* owner = nullptr;
    auto* clip = findClip(id, &owner);
    if (clip == nullptr)
        return {};
    if (!std::isfinite(atBeat) || atBeat <= 0.0 || atBeat >= clip->lengthBeats)
        return {};
    if (static_cast<int>(owner->size()) >= kMaxClipsPerTrack)
        return {};

    return applyMutation([&]() -> std::pair<ClipId, ClipId> {
        noteSyncTempo(song != nullptr ? song->map : nullptr);
        const double rightStart = clip->startBeat + atBeat;
        const double rightLength = clip->lengthBeats - atBeat;
        const juce::String rightName = clip->name;

        // The shared cut rule (partitionNotesAt): a straddling note's left half keeps its id, the
        // right half gets a fresh one.
        std::vector<MidiNote> leftNotes;
        std::vector<MidiNote> rightNotes;
        partitionNotesAt(
            clip->notes, atBeat, [this](const MidiNote&) { return NoteId{nextNoteId++}; }, leftNotes, rightNotes);

        const auto rightCc = ccAfter(clip->ccLanes, atBeat);
        clip->ccLanes = ccBefore(clip->ccLanes, atBeat);
        clip->notes = std::move(leftNotes);
        clip->lengthBeats = atBeat;
        // Neither half is the content the group shares any more, so both leave it (the right half
        // starts unlinked); a member left alone is unlinked by dissolveLoneLinkGroups.
        clip->linkGroup = 0;
        clip->humTake.reset(); // the take describes the uncut clip; neither half keeps it

        Clip right;
        right.id = ClipId{nextClipId++};
        right.name = rightName;
        right.startBeat = rightStart;
        right.lengthBeats = rightLength;
        right.notes = std::move(rightNotes);
        right.ccLanes = rightCc;
        // The halves keep pointing at the same asset with the same gain, and
        // each keeps the fade at the edge it still owns (the left half's fade-out and the right
        // half's fade-in are at the cut, where there is nothing to fade). `sourceStartSeconds` is
        // advanced only when the caller supplied a tempo (see above).
        right.assetRef = clip->assetRef;
        right.gainDb = clip->gainDb;
        right.fadeOutBeats = clip->fadeOutBeats;
        right.fadeOutCurve = clip->fadeOutCurve;
        right.sourceStartSeconds = clip->sourceStartSeconds;
        right.sourceBpm = clip->sourceBpm;
        right.pitchSemitones = clip->pitchSemitones;
        right.pickedLane = clip->pickedLane;
        // A warped clip knows its own beat length, so it advances even without a song tempo.
        if (clip->assetRef.isNotEmpty() && (song != nullptr || clip->sourceBpm > 0.0))
            right.sourceStartSeconds +=
                clipSecondsBetween(*clip, clip->startBeat, rightStart, song != nullptr ? *song : SongTempo{0.0});
        // Both halves inherit the mute: cutting a muted clip in two is a cut, not an un-mute of
        // half of it. (The left half keeps its own flag by simply not being rewritten.) Each note's
        // own muted flag rides along in the struct copies above, including the straddling note's
        // two halves.
        right.muted = clip->muted;
        right.stepsPerBar = clip->stepsPerBar;
        right.drumStep = clip->drumStep;
        right.swing = clip->swing;
        right.swingStep = clip->swingStep;
        right.humanise = clip->humanise;
        right.variation = clip->variation;
        right.humaniseStep = clip->humaniseStep;
        right.drumStyle = clip->drumStyle;
        right.drumRows = clip->drumRows;
        right.mutedPitches = clip->mutedPitches;
        right.soloPitches = clip->soloPitches;
        right.scale = clip->scale;
        right.scaleVisible = clip->scaleVisible;
        right.noteRange = clip->noteRange;
        right.stretchOrigin = clip->stretchOrigin;
        clip->fadeOutBeats = 0.0;
        clip->fadeOutCurve = 0.0;

        // `clip` (and therefore `id`, the original/left id) stays valid; only insert may
        // reallocate, and we don't dereference `clip` again after this point.
        const auto pos = std::lower_bound(owner->begin(), owner->end(), right, clipLess);
        const auto insertedIt = owner->insert(pos, std::move(right));
        return std::make_pair(id, insertedIt->id);
    });
}

bool TimelineDoc::joinClips(ClipId a, ClipId b) {
    if (a == b)
        return false;
    std::vector<Clip>* ownerA = nullptr;
    std::vector<Clip>* ownerB = nullptr;
    auto* clipA = findClip(a, &ownerA);
    auto* clipB = findClip(b, &ownerB);
    if (clipA == nullptr || clipB == nullptr)
        return false;
    if (ownerA != ownerB)
        return false;
    if (!(clipA->startBeat < clipB->startBeat))
        return false;
    if (clipB->startBeat < clipA->startBeat + clipA->lengthBeats) // overlap
        return false;
    if (clipA->notes.size() + clipB->notes.size() > static_cast<size_t>(kMaxNotesPerClip))
        return false;

    return applyMutation([&] {
        const double rebase = clipB->startBeat - clipA->startBeat;
        const double newEnd = clipB->startBeat + clipB->lengthBeats;

        std::vector<MidiNote> rebasedB;
        rebasedB.reserve(clipB->notes.size());
        for (const auto& note : clipB->notes) {
            MidiNote moved = note;
            moved.startBeat += rebase;
            rebasedB.push_back(moved);
        }

        std::vector<MidiNote> merged;
        merged.reserve(clipA->notes.size() + rebasedB.size());
        std::merge(clipA->notes.begin(), clipA->notes.end(), rebasedB.begin(), rebasedB.end(),
                   std::back_inserter(merged), noteLess);
        clipA->notes = std::move(merged);
        clipA->ccLanes = ccJoined(clipA->ccLanes, clipB->ccLanes, clipA->lengthBeats, rebase);
        clipA->lengthBeats = newEnd - clipA->startBeat;
        // `a` keeps its OWN asset, gain, source offset and fade-in; `b`'s are dropped along
        // with `b`. Two audio clips naming different assets cannot become one clip naming both, so
        // "the survivor's asset wins" is the only answer that doesn't invent a crossfade. `a` does
        // inherit b's fade-OUT, because that edge is now a's. `a`'s `muted` is likewise left
        // untouched — the survivor's state is the one that survives — while each merged note keeps
        // its own muted flag through the struct copies above.
        clipA->fadeOutBeats = clipB->fadeOutBeats;
        clipA->fadeOutCurve = clipB->fadeOutCurve;
        // The glued clip is new content, so it leaves its link group (b's group loses b with it).
        clipA->linkGroup = 0;
        clipA->humTake.reset();

        // Erase b last: clipA and clipB alias the same vector, but nothing above dereferences
        // clipA or clipB again after this.
        ownerA->erase(ownerA->begin() + (clipB - ownerA->data()));
        return true;
    });
}

ClipId TimelineDoc::duplicateClip(ClipId id) { return duplicateClipImpl(id, false); }

// `linked` is duplicateClipLinked: the copy joins the source's link group, which is created (from
// the clip-id counter, see TimelineDocLinkedClips.cpp) when the source is not linked yet. Audio
// clips are never linked, so a linked duplicate of one is refused.
ClipId TimelineDoc::duplicateClipImpl(ClipId id, bool linked) {
    std::vector<Clip>* owner = nullptr;
    auto* clip = findClip(id, &owner);
    if (clip == nullptr || (linked && clip->assetRef.isNotEmpty()))
        return {};
    if (static_cast<int>(owner->size()) >= kMaxClipsPerTrack)
        return {};

    return applyMutation([&] {
        if (linked && clip->linkGroup == 0)
            clip->linkGroup = nextClipId++;
        Clip dup;
        dup.linkGroup = linked ? clip->linkGroup : 0;
        dup.id = ClipId{nextClipId++};
        dup.name = clip->name;
        dup.startBeat = clip->startBeat + clip->lengthBeats;
        dup.lengthBeats = clip->lengthBeats;
        // A duplicate plays the same asset, from the same offset, with the same gain and
        // fades. Nothing here needs a tempo map (unlike splitClip), so the copy is exact.
        dup.assetRef = clip->assetRef;
        dup.gainDb = clip->gainDb;
        dup.fadeInBeats = clip->fadeInBeats;
        dup.fadeOutBeats = clip->fadeOutBeats;
        dup.fadeInCurve = clip->fadeInCurve;
        dup.fadeOutCurve = clip->fadeOutCurve;
        dup.sourceStartSeconds = clip->sourceStartSeconds;
        dup.sourceBpm = clip->sourceBpm;
        dup.pitchSemitones = clip->pitchSemitones;
        dup.pickedLane = clip->pickedLane;
        // Copied field by field rather than by struct assignment (the ids must not be), so `muted`
        // has to be listed here explicitly — a duplicate of a muted clip is muted.
        dup.muted = clip->muted;
        dup.stepsPerBar = clip->stepsPerBar;
        dup.drumStep = clip->drumStep;
        dup.swing = clip->swing;
        dup.swingStep = clip->swingStep;
        dup.humanise = clip->humanise;
        dup.variation = clip->variation;
        dup.humaniseStep = clip->humaniseStep;
        dup.drumStyle = clip->drumStyle;
        dup.drumRows = clip->drumRows;
        dup.mutedPitches = clip->mutedPitches;
        dup.soloPitches = clip->soloPitches;
        dup.scale = clip->scale;
        dup.scaleVisible = clip->scaleVisible;
        dup.noteRange = clip->noteRange;
        dup.stretchOrigin = clip->stretchOrigin;
        dup.humTake = clip->humTake;
        dup.ccLanes = clip->ccLanes;
        dup.notes.reserve(clip->notes.size());
        for (const auto& note : clip->notes) {
            MidiNote copy = note;
            copy.id = NoteId{nextNoteId++};
            dup.notes.push_back(copy);
        }
        // Ids are assigned in the same relative order as the source's already-sorted notes, so
        // the copy is sorted too — no re-sort needed.
        const auto pos = std::lower_bound(owner->begin(), owner->end(), dup, clipLess);
        return owner->insert(pos, std::move(dup))->id;
    });
}

// ---------------------------------------------------------------- audio clips --

bool TimelineDoc::isValidAssetRef(const juce::String& ref) { return isValidAssetRefString(ref); }

bool TimelineDoc::setClipAsset(ClipId id, const juce::String& assetRef, double sourceStartSeconds) {
    if (!isValidAssetRefString(assetRef) || !isFiniteAtOrAfterZero(sourceStartSeconds))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->assetRef == assetRef && clip->sourceStartSeconds == sourceStartSeconds)
        return true; // already there: no revision bump, no notification

    return applyMutation([&] {
        // A clip pointed at another asset no longer plays what the origin was stretched into.
        if (clip->assetRef != assetRef)
            clip->stretchOrigin = std::nullopt;
        // Nothing left to shift: a pitch without audio would make the file unloadable.
        if (assetRef.isEmpty())
            clip->pitchSemitones = 0.0;
        if (assetRef.isNotEmpty())
            clip->humTake.reset(); // a take belongs to a MIDI clip only
        clip->assetRef = assetRef;
        clip->sourceStartSeconds = sourceStartSeconds;
        return true;
    });
}

bool TimelineDoc::setClipStretchOrigin(ClipId id, const std::optional<Clip::StretchOrigin>& origin) {
    if (origin && !detail::isValidStretchOrigin(*origin))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->stretchOrigin == origin)
        return true;
    return applyMutation([&] {
        clip->stretchOrigin = origin;
        return true;
    });
}

bool TimelineDoc::setClipSourceBpm(ClipId id, double sourceBpm) {
    if (!std::isfinite(sourceBpm) || !Clip::isValidSourceBpm(sourceBpm))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->sourceBpm == sourceBpm)
        return true;
    return applyMutation([&] {
        clip->sourceBpm = sourceBpm;
        return true;
    });
}

bool TimelineDoc::setClipPitchSemitones(ClipId id, double semitones) {
    if (!isValidClipPitch(semitones))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr || clip->assetRef.isEmpty())
        return false;
    const double kept = clampedClipPitch(semitones);
    if (clip->pitchSemitones == kept)
        return true;
    return applyMutation([&] {
        clip->pitchSemitones = kept;
        return true;
    });
}

bool TimelineDoc::setClipGainDb(ClipId id, double gainDb) {
    if (!std::isfinite(gainDb))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->gainDb == gainDb)
        return true;

    return applyMutation([&] {
        clip->gainDb = gainDb;
        return true;
    });
}

bool TimelineDoc::setClipFades(ClipId id, double fadeInBeats, double fadeOutBeats) {
    if (!isFiniteAtOrAfterZero(fadeInBeats) || !isFiniteAtOrAfterZero(fadeOutBeats))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->fadeInBeats == fadeInBeats && clip->fadeOutBeats == fadeOutBeats)
        return true;

    return applyMutation([&] {
        clip->fadeInBeats = fadeInBeats;
        clip->fadeOutBeats = fadeOutBeats;
        return true;
    });
}

bool TimelineDoc::setClipFadeCurves(ClipId id, double fadeInCurve, double fadeOutCurve) {
    if (!isValidFadeCurve(fadeInCurve) || !isValidFadeCurve(fadeOutCurve))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (clip->fadeInCurve == fadeInCurve && clip->fadeOutCurve == fadeOutCurve)
        return true;

    return applyMutation([&] {
        clip->fadeInCurve = fadeInCurve;
        clip->fadeOutCurve = fadeOutCurve;
        return true;
    });
}

// The preview sits beside the document, not in it: toVar never sees it, so an undo step or a save cannot capture it,
// and it neither bumps the revision nor tells the listeners (autosave, the dirty flag and the panel's rebuilds stay
// quiet while a handle is dragged). The one hook republishes the timeline, so the audio thread hears it at once.
void TimelineDoc::setClipMixPreview(const std::optional<ClipMixPreview>& preview) {
    if (preview == mixPreview_)
        return;
    mixPreview_ = preview;
    if (onMixPreviewChanged)
        onMixPreviewChanged();
}

} // namespace synth
