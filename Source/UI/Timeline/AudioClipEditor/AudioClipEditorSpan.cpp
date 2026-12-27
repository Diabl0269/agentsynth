#include "AudioClipEditorSpan.h"

#include <algorithm>
#include <cmath>

namespace synth::ui::audiospan {

namespace {
constexpr double kBeatTolerance = 1.0e-6; // a rounding error left by a cut or a join
constexpr double kSourceToleranceSeconds = 1.0e-4;
} // namespace

AudioClipSpan of(synth::ClipRow row, const synth::Clip& clip) noexcept {
    return {row.track, clip.startBeat, clip.startBeat + clip.lengthBeats, {}, row.lane};
}

namespace {
bool contains(const std::vector<synth::ClipId>& ids, synth::ClipId id) noexcept {
    return std::find(ids.begin(), ids.end(), id) != ids.end();
}
} // namespace

const synth::Clip* clipIn(const synth::Track& track, synth::ClipId id) noexcept {
    const auto in = [id](const std::vector<synth::Clip>& clips) -> const synth::Clip* {
        const auto it = std::find_if(clips.begin(), clips.end(), [id](const auto& c) { return c.id == id; });
        return it != clips.end() ? &*it : nullptr;
    };
    const auto* found = in(track.clips);
    for (std::size_t i = 0; found == nullptr && i < track.takeLanes.size(); ++i)
        found = in(track.takeLanes[i].clips);
    return found;
}

AudioClipSpan opened(const synth::TimelineDoc& doc, synth::ClipRow row, const synth::Clip& clip) {
    auto span = of(row, clip);
    for (const auto id : piecesIn(doc, span))
        if (!(id == clip.id))
            span.outsiders.push_back(id);
    return span;
}

bool holds(const AudioClipSpan& span, const synth::Clip& clip) noexcept {
    return clip.startBeat >= span.start - kBeatTolerance &&
           clip.startBeat + clip.lengthBeats <= span.end + kBeatTolerance;
}

std::vector<synth::ClipId> piecesIn(const synth::TimelineDoc& doc, const AudioClipSpan& span) {
    std::vector<const synth::Clip*> found;
    if (const auto* clips = doc.getRowClips(span.row()))
        for (const auto& clip : *clips)
            if (!clip.assetRef.isEmpty() && holds(span, clip) && !contains(span.outsiders, clip.id))
                found.push_back(&clip);
    std::stable_sort(found.begin(), found.end(), [](auto* a, auto* b) { return a->startBeat < b->startBeat; });
    std::vector<synth::ClipId> ids;
    for (const auto* clip : found)
        ids.push_back(clip->id);
    return ids;
}

namespace {
// Drops the outsiders that are gone (an undo can hand a freed id to a new cut) and marks the newcomers that lie over a
// piece.
void refreshOutsiders(const synth::TimelineDoc& doc, AudioClipSpan& span, const std::vector<synth::ClipId>& known) {
    std::erase_if(span.outsiders, [&](auto id) { return !(doc.getRowForClip(id) == span.row()); });
    for (const auto id : piecesIn(doc, span)) {
        if (contains(known, id))
            continue;
        const auto& fresh = *doc.getClip(id);
        const bool overAPiece = std::any_of(known.begin(), known.end(), [&](auto other) {
            const auto* piece = doc.getClip(other);
            return piece != nullptr && !contains(span.outsiders, other) && holds(span, *piece) &&
                   fresh.startBeat < piece->startBeat + piece->lengthBeats - kBeatTolerance &&
                   fresh.startBeat + fresh.lengthBeats > piece->startBeat + kBeatTolerance;
        });
        if (overAPiece)
            span.outsiders.push_back(id);
    }
}
} // namespace

Followed follow(const synth::TimelineDoc& doc, AudioClipSpan span, synth::ClipId current, double currentStart,
                const std::vector<synth::ClipId>& known) {
    const auto* clip = doc.getClip(current);
    const auto row = doc.getRowForClip(current);
    if (clip != nullptr && !clip->assetRef.isEmpty() && (!(row == span.row()) || !holds(span, *clip)))
        span = opened(doc, row, *clip);
    else
        refreshOutsiders(doc, span, known);
    const auto pieces = piecesIn(doc, span);
    if (std::any_of(pieces.begin(), pieces.end(), [&](auto id) { return id == current; }))
        return {span, current};
    synth::ClipId best;
    double bestDistance = 0.0;
    for (const auto id : pieces) {
        const auto* piece = doc.getClip(id);
        const double end = piece->startBeat + piece->lengthBeats;
        const double distance = currentStart < piece->startBeat ? piece->startBeat - currentStart
                                : currentStart >= end           ? currentStart - end + kBeatTolerance
                                                                : 0.0;
        if (!best.isValid() || distance < bestDistance) {
            best = id;
            bestDistance = distance;
        }
    }
    return {span, best};
}

namespace {
struct Cuts {
    bool overlaps, atStart, atEnd;
};
Cuts cutsOf(const synth::Clip& clip, const AudioClipSpan& part) noexcept {
    const double end = clip.startBeat + clip.lengthBeats;
    const auto within = [&](double beat) {
        return beat > clip.startBeat + kBeatTolerance && beat < end - kBeatTolerance;
    };
    return {clip.startBeat < part.end - kBeatTolerance && end > part.start + kBeatTolerance, within(part.start),
            within(part.end)};
}
} // namespace

PartContents contentsOf(const synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part) {
    PartContents out;
    for (const auto id : piecesIn(doc, span)) {
        const auto cuts = cutsOf(*doc.getClip(id), part);
        out.audio = out.audio || cuts.overlaps;
        out.audioOutside = out.audioOutside || !cuts.overlaps || cuts.atStart || cuts.atEnd;
        out.cutsAPiece = out.cutsAPiece || cuts.atStart || cuts.atEnd;
    }
    return out;
}

bool hasRoomToCut(const synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part) {
    int added = 0;
    for (const auto id : piecesIn(doc, span)) {
        const auto cuts = cutsOf(*doc.getClip(id), part);
        added += (cuts.overlaps && cuts.atStart ? 1 : 0) + (cuts.overlaps && cuts.atEnd ? 1 : 0);
    }
    const auto* clips = doc.getRowClips(span.row());
    return clips != nullptr && (int)clips->size() + added <= synth::TimelineDoc::kMaxClipsPerTrack;
}

// An edge that all but sits on a piece's own edge is moved right off the piece, so no sliver is ever cut.
std::optional<std::vector<synth::ClipId>> cutAtEdges(synth::TimelineDoc& doc, const AudioClipSpan& span,
                                                     const AudioClipSpan& part, const synth::SongTempo& song) {
    std::vector<synth::ClipId> inside;
    for (const auto id : piecesIn(doc, span)) {
        const auto clip = *doc.getClip(id);
        const auto cuts = cutsOf(clip, part);
        if (!cuts.overlaps)
            continue;
        const double from = cuts.atStart ? part.start : clip.startBeat;
        const double to = cuts.atEnd ? part.end : clip.startBeat + clip.lengthBeats + 1.0;
        const auto cut = synth::splitClipAtSongEdges(doc, id, from, to, song);
        const auto* made = doc.getClip(cut);
        if (made == nullptr || made->startBeat < from - kBeatTolerance ||
            made->startBeat + made->lengthBeats > to + kBeatTolerance)
            return std::nullopt;
        inside.push_back(cut);
    }
    return inside;
}

std::vector<synth::Clip> partsOf(const synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part,
                                 const synth::SongTempo& song) {
    std::vector<synth::Clip> out;
    for (const auto id : piecesIn(doc, span)) {
        auto clip = *doc.getClip(id);
        const auto cuts = cutsOf(clip, part);
        if (!cuts.overlaps)
            continue;
        const double from = cuts.atStart ? part.start : clip.startBeat;
        const double to = cuts.atEnd ? part.end : clip.startBeat + clip.lengthBeats;
        clip.sourceStartSeconds += synth::clipSecondsBetween(clip, clip.startBeat, from, song);
        clip.startBeat = from;
        clip.lengthBeats = to - from;
        out.push_back(std::move(clip));
    }
    return out;
}

juce::String glueRefusal(const synth::TimelineDoc& doc, synth::ClipId left, synth::ClipId right,
                         const synth::SongTempo& song) {
    const auto* a = doc.getClip(left);
    const auto* b = doc.getClip(right);
    if (a == nullptr || b == nullptr)
        return "Nothing to glue";
    if (std::abs(a->startBeat + a->lengthBeats - b->startBeat) > kBeatTolerance)
        return "Can't glue: the pieces do not touch";
    if (a->assetRef != b->assetRef || a->sourceBpm != b->sourceBpm || a->stretchOrigin != b->stretchOrigin)
        return "Can't glue: the pieces play different audio";
    if (a->gainDb != b->gainDb)
        return "Can't glue: the pieces have different gain";
    if (a->pitchSemitones != b->pitchSemitones)
        return "Can't glue: the pieces have different pitch";
    if (a->muted != b->muted)
        return "Can't glue: one piece is muted and the other is not";
    if (a->fadeOutBeats > 0.0 || b->fadeInBeats > 0.0)
        return "Can't glue: there is a fade where the pieces meet";
    const double next =
        a->sourceStartSeconds + synth::clipSecondsBetween(*a, a->startBeat, a->startBeat + a->lengthBeats, song);
    if (std::abs(next - b->sourceStartSeconds) > kSourceToleranceSeconds)
        return "Can't glue: the audio does not carry straight on from one piece to the next";
    return {};
}

} // namespace synth::ui::audiospan
