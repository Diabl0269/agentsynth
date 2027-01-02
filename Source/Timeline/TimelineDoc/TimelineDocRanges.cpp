// Concern: range edits — the Range tool's composed operations (tempo-aware split, edge trims,
// splitting a track span at both range edges, deleting a range with or without closing the gap,
// and the detached clipped copy a range copy captures).
//
// Every entry point takes the song's tempo from the caller because this document deliberately has
// none (see the TimelineDoc class comment), yet moving an audio clip's LEFT edge has to move
// where it starts reading its asset — otherwise the audio slides under the clip instead of the
// clip being cut out of it. That is the one thing splitClip deliberately does not do, and the
// reason these edits are not simply compositions of it.
#include "ClipEdgeSizing.h"
#include "Timeline/ClipSourceTime.h"
#include "Timeline/ControllerLanes.h"
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"

#include <algorithm>
#include <cmath>

namespace synth {

using namespace detail;

namespace {
// A range is a finite, non-empty, non-negative beat span.
bool isValidBeatRange(double startBeat, double endBeat) noexcept {
    return isFiniteAtOrAfterZero(startBeat) && std::isfinite(endBeat) && endBeat > startBeat;
}

// A note cut by a trim keeps its own id on the piece that survives (the other piece is discarded).
NoteId keepOriginalId(const MidiNote& original) noexcept { return original.id; }
} // namespace

// splitClip with a tempo: the right half of an audio clip advances its sourceStartSeconds by the
// cut offset, so it keeps playing the audio that was under it before the cut.
std::pair<ClipId, ClipId> TimelineDoc::splitClipAtTempo(ClipId id, double atBeat, const SongTempo& song) {
    if (!isFinitePositive(song.secondsPerBeat))
        return {};
    return splitClipImpl(id, atBeat, &song);
}

// Shrinks the clip from the left. Notes before the new edge are dropped, a straddling note is
// truncated (keeping its id), the rest are re-based so the clip's content stays where it was on the
// timeline. The fade-in is zeroed: the new edge is a cut, exactly like the right half of a split.
// Shrink-only on purpose — growing a clip leftwards would need a negative sourceStartSeconds for
// an audio clip recorded from its first frame.
bool TimelineDoc::trimClipStart(ClipId id, double newStartBeat, const SongTempo& song) {
    if (!std::isfinite(newStartBeat) || !isFinitePositive(song.secondsPerBeat))
        return false;
    std::vector<Clip>* owner = nullptr;
    auto* clip = findClip(id, &owner);
    if (clip == nullptr)
        return false;
    const double end = clip->startBeat + clip->lengthBeats;
    if (!(newStartBeat > clip->startBeat && newStartBeat < end))
        return false;

    return applyMutation([&] {
        noteSyncTempo(song.map);
        const double trimmed = newStartBeat - clip->startBeat;
        const double cutSeconds = clipSecondsBetween(*clip, clip->startBeat, newStartBeat, song);
        std::vector<MidiNote> dropped;
        std::vector<MidiNote> kept;
        partitionNotesAt(clip->notes, trimmed, keepOriginalId, dropped, kept);

        // Lift and re-insert, as moveClip does: the start participates in the clip ordering.
        const auto index = clip - owner->data();
        Clip moved = std::move(*clip);
        moved.notes = std::move(kept);
        moved.ccLanes = ccAfter(moved.ccLanes, trimmed);
        moved.startBeat = newStartBeat;
        moved.lengthBeats = end - newStartBeat;
        moved.fadeInBeats = 0.0;
        moved.fadeInCurve = 0.0;
        moved.linkGroup = 0; // a cut edge is new content: the clip leaves its link group
        moved.humTake.reset();
        if (moved.assetRef.isNotEmpty())
            moved.sourceStartSeconds += cutSeconds;
        owner->erase(owner->begin() + index);
        const auto pos = std::lower_bound(owner->begin(), owner->end(), moved, clipLess);
        owner->insert(pos, std::move(moved));
        return true;
    });
}

// The Trim case of resizeClipEdge: notes keep their absolute beat, see clipEdgeResult.
bool TimelineDoc::resizeClipLeft(ClipId id, double newStartBeat) {
    return resizeClipEdge(id, ClipEdge::Left, ClipSizingMode::Trim, newStartBeat);
}

// One edge drag of a MIDI clip, committed by the same clipEdgeResult the clip lane previews with. A left Trim
// re-bases this clip's notes, so it leaves its link group (as every cut edge does); every other mode keeps the
// notes shared or changes them all alike, so the group follows in the same mutation. Fades are left alone: the
// edge is a resize, not a cut (an audio left Trim only shortens a fade to fit). An audio clip is taken only for a left
// Trim with a tempo, which also moves its source offset; every other audio edge is refused.
bool TimelineDoc::resizeClipEdge(ClipId id, ClipEdge edge, ClipSizingMode mode, double edgeBeat,
                                 const TempoMapData* tempo) {
    if (!isFiniteAtOrAfterZero(edgeBeat))
        return false;
    std::vector<Clip>* owner = nullptr;
    auto* clip = findClip(id, &owner);
    if (clip == nullptr ||
        (clip->assetRef.isNotEmpty() && !(edge == ClipEdge::Left && mode == ClipSizingMode::Trim && tempo != nullptr)))
        return false;
    const double end = clip->startBeat + clip->lengthBeats;
    const double newStart = edge == ClipEdge::Left ? edgeBeat : clip->startBeat;
    const double newLength = edge == ClipEdge::Left ? end - edgeBeat : edgeBeat - clip->startBeat;
    if (!(newLength > 0.0))
        return false;
    auto result = clipEdgeResult(*clip, edge, mode, newStart, newLength, tempo);
    if (result.startBeat == clip->startBeat && result.lengthBeats == clip->lengthBeats)
        return true;

    return applyMutation([&] {
        noteSyncTempo(tempo);
        // Lift and re-insert, as moveClip does: the start participates in the clip ordering.
        const auto index = clip - owner->data();
        Clip moved = std::move(*clip);
        moved.notes = std::move(result.notes);
        moved.ccLanes = std::move(result.ccLanes);
        moved.startBeat = result.startBeat;
        moved.lengthBeats = result.lengthBeats;
        moved.sourceStartSeconds = result.sourceStartSeconds;
        moved.fadeInBeats = result.fadeInBeats;
        moved.fadeOutBeats = result.fadeOutBeats;
        if (edge == ClipEdge::Left && mode == ClipSizingMode::Trim)
            moved.linkGroup = 0;
        // Re-based or re-timed notes no longer line up with the take.
        if (mode == ClipSizingMode::Stretch || (edge == ClipEdge::Left && mode == ClipSizingMode::Trim))
            moved.humTake.reset();
        owner->erase(owner->begin() + index);
        const auto pos = std::lower_bound(owner->begin(), owner->end(), moved, clipLess);
        const auto inserted = owner->insert(pos, std::move(moved));
        if (inserted->linkGroup != 0)
            syncLinkedClips(*inserted);
        return true;
    });
}

// Shrinks the clip from the right. Unlike resizeClip (which leaves notes past the end in place,
// merely unheard), a trim CUTS them — a range delete must actually delete what it covered, or a
// later resize would bring it back. The fade-out is zeroed: the new edge is a cut.
bool TimelineDoc::trimClipEnd(ClipId id, double newEndBeat) {
    if (!std::isfinite(newEndBeat))
        return false;
    auto* clip = findClip(id);
    if (clip == nullptr)
        return false;
    if (!(newEndBeat > clip->startBeat && newEndBeat < clip->startBeat + clip->lengthBeats))
        return false;

    return applyMutation([&] {
        const double length = newEndBeat - clip->startBeat;
        std::vector<MidiNote> kept;
        std::vector<MidiNote> dropped;
        partitionNotesAt(clip->notes, length, keepOriginalId, kept, dropped);
        clip->notes = std::move(kept);
        clip->ccLanes = ccBefore(clip->ccLanes, length);
        clip->lengthBeats = length; // length doesn't participate in the clip ordering
        clip->fadeOutBeats = 0.0;
        clip->fadeOutCurve = 0.0;
        clip->linkGroup = 0; // a cut is new content, like a split: the clip leaves its link group
        clip->humTake.reset();
        return true;
    });
}

// A split at the left edge leaves `id` on the outside piece and hands the inside piece a new id, which may itself
// straddle the right edge.
ClipId TimelineDoc::splitClipAtRangeEdges(ClipId id, double startBeat, double endBeat, const SongTempo& song) {
    auto current = id;
    if (const auto* clip = getClip(current); clip != nullptr && clip->startBeat < startBeat)
        if (const auto parts = splitClipAtTempo(current, startBeat - clip->startBeat, song); parts.second.isValid())
            current = parts.second;
    if (const auto* clip = getClip(current); clip != nullptr && clip->startBeat < endBeat)
        splitClipAtTempo(current, endBeat - clip->startBeat, song);
    return current;
}

// Clip ids are snapshotted per track before anything is split — every split re-seats the track's
// clip vector — and re-resolved afterwards, so the returned ids reflect the final layout.
std::vector<ClipId> TimelineDoc::splitClipsAtRangeEdges(const std::vector<TrackId>& trackIds, double startBeat,
                                                        double endBeat, const SongTempo& song) {
    std::vector<ClipId> inside;
    if (!isValidBeatRange(startBeat, endBeat) || !isFinitePositive(song.secondsPerBeat))
        return inside;

    for (const auto trackId : trackIds) {
        const auto* track = findTrack(trackId);
        if (track == nullptr)
            continue;

        std::vector<ClipId> ids;
        for (const auto& clip : track->clips)
            ids.push_back(clip.id);

        for (const auto id : ids)
            splitClipAtRangeEdges(id, startBeat, endBeat, song);

        if (const auto* after = findTrack(trackId))
            for (const auto& clip : after->clips)
                if (clip.startBeat >= startBeat && clip.startBeat + clip.lengthBeats <= endBeat)
                    inside.push_back(clip.id);
    }
    return inside;
}

// Per overlapping clip: wholly inside -> removed; straddling one edge -> trimmed back to it;
// straddling both -> split at the right edge (tempo-aware, so the right piece keeps its audio) and
// the left piece trimmed. With `closeGap`, every clip on those tracks at or after the range end
// then moves left by the range length — ONLY on the range's own tracks, and only clips: automation
// breakpoints and markers are left where they are (a range covers clip lanes, not the timebase).
bool TimelineDoc::deleteRange(const std::vector<TrackId>& trackIds, double startBeat, double endBeat, bool closeGap,
                              const SongTempo& song) {
    return deleteRowRange({trackIds.begin(), trackIds.end()}, startBeat, endBeat, closeGap, song);
}

bool TimelineDoc::deleteRowRange(const std::vector<ClipRow>& rows, double startBeat, double endBeat, bool closeGap,
                                 const SongTempo& song) {
    if (!isValidBeatRange(startBeat, endBeat) || !isFinitePositive(song.secondsPerBeat))
        return false;

    const NotificationBatch oneNotification(*this);
    bool changed = false;
    for (const auto& row : rows) {
        const auto* clips = getRowClips(row);
        if (clips == nullptr)
            continue;

        // Snapshot first: every edit below re-seats this row's clip vector.
        struct Span {
            ClipId id;
            double start = 0.0;
            double end = 0.0;
        };
        std::vector<Span> overlapping;
        for (const auto& clip : *clips) {
            const double end = clip.startBeat + clip.lengthBeats;
            if (clip.startBeat < endBeat && end > startBeat)
                overlapping.push_back({clip.id, clip.startBeat, end});
        }

        for (const auto& span : overlapping) {
            if (span.start >= startBeat && span.end <= endBeat) {
                changed |= removeClip(span.id);
            } else if (span.start < startBeat && span.end > endBeat) {
                changed |= splitClipAtTempo(span.id, endBeat - span.start, song).second.isValid();
                changed |= trimClipEnd(span.id, startBeat);
            } else if (span.start < startBeat) {
                changed |= trimClipEnd(span.id, startBeat);
            } else {
                changed |= trimClipStart(span.id, endBeat, song);
            }
        }

        if (!closeGap)
            continue;
        std::vector<std::pair<ClipId, double>> later;
        for (const auto& clip : *getRowClips(row))
            if (clip.startBeat >= endBeat)
                later.emplace_back(clip.id, clip.startBeat);
        const double gap = endBeat - startBeat;
        for (const auto& [id, start] : later)
            changed |= moveClip(id, std::max(0.0, start - gap));
    }
    return changed;
}

// The detached copy a range copy captures. Same cut rule as the doc edits above (so what is pasted
// is exactly what a delete of the same range would have removed): notes clipped and re-based to
// the fragment's own start, an audio fragment's sourceStartSeconds advanced by the part cut off its
// left, and the fade at any cut edge zeroed while a surviving original edge keeps its own. The id
// and every other field are the source clip's — the copy is not in any doc, so nothing resolves it.
std::optional<Clip> TimelineDoc::clipToRange(const Clip& clip, double startBeat, double endBeat,
                                             const SongTempo& song) {
    if (!isValidBeatRange(startBeat, endBeat) || !isFinitePositive(song.secondsPerBeat))
        return std::nullopt;
    const double clipEnd = clip.startBeat + clip.lengthBeats;
    if (!(clip.startBeat < endBeat && clipEnd > startBeat))
        return std::nullopt;

    Clip fragment = clip;
    fragment.linkGroup = 0; // a detached copy belongs to no link group
    const double newStart = std::max(clip.startBeat, startBeat);
    const double newEnd = std::min(clipEnd, endBeat);

    if (newStart > clip.startBeat) {
        const double cut = newStart - clip.startBeat;
        std::vector<MidiNote> dropped;
        std::vector<MidiNote> kept;
        partitionNotesAt(fragment.notes, cut, keepOriginalId, dropped, kept);
        fragment.notes = std::move(kept);
        fragment.ccLanes = ccAfter(fragment.ccLanes, cut);
        fragment.fadeInBeats = 0.0;
        fragment.fadeInCurve = 0.0;
        if (fragment.assetRef.isNotEmpty())
            fragment.sourceStartSeconds += clipSecondsBetween(fragment, clip.startBeat, newStart, song);
    }
    if (newEnd < clipEnd) {
        std::vector<MidiNote> kept;
        std::vector<MidiNote> dropped;
        partitionNotesAt(fragment.notes, newEnd - newStart, keepOriginalId, kept, dropped);
        fragment.notes = std::move(kept);
        fragment.ccLanes = ccBefore(fragment.ccLanes, newEnd - newStart);
        fragment.fadeOutBeats = 0.0;
        fragment.fadeOutCurve = 0.0;
    }
    if (newStart > clip.startBeat || newEnd < clipEnd)
        fragment.humTake.reset();
    fragment.startBeat = newStart;
    fragment.lengthBeats = newEnd - newStart;
    return fragment;
}

} // namespace synth
