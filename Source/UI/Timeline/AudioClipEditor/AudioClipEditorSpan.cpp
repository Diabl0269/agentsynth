#include "AudioClipEditorSpan.h"

#include <algorithm>
#include <cmath>

namespace synth::ui::audiospan {

namespace {
constexpr double kBeatTolerance = 1.0e-6; // a rounding error left by a cut or a join
constexpr double kSourceToleranceSeconds = 1.0e-4;
} // namespace

AudioClipSpan of(synth::TrackId track, const synth::Clip& clip) noexcept {
    return {track, clip.startBeat, clip.startBeat + clip.lengthBeats};
}

bool holds(const AudioClipSpan& span, const synth::Clip& clip) noexcept {
    return clip.startBeat >= span.start - kBeatTolerance &&
           clip.startBeat + clip.lengthBeats <= span.end + kBeatTolerance;
}

std::vector<synth::ClipId> piecesIn(const synth::TimelineDoc& doc, const AudioClipSpan& span) {
    std::vector<const synth::Clip*> found;
    for (const auto& track : doc.getTracks()) {
        if (track.id.value != span.track.value)
            continue;
        for (const auto& clip : track.clips)
            if (!clip.assetRef.isEmpty() && holds(span, clip))
                found.push_back(&clip);
    }
    std::stable_sort(found.begin(), found.end(), [](auto* a, auto* b) { return a->startBeat < b->startBeat; });
    std::vector<synth::ClipId> ids;
    for (const auto* clip : found)
        ids.push_back(clip->id);
    return ids;
}

Followed follow(const synth::TimelineDoc& doc, AudioClipSpan span, synth::ClipId current, double currentStart) {
    const auto* clip = doc.getClip(current);
    const auto* track = doc.getTrackForClip(current);
    if (clip != nullptr && track != nullptr && !clip->assetRef.isEmpty() &&
        (track->id.value != span.track.value || !holds(span, *clip)))
        span = of(track->id, *clip);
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

// An edge that all but sits on a piece's own edge is moved right off the piece, so no sliver is ever cut.
std::vector<synth::ClipId> cutAtEdges(synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part,
                                      double songSecondsPerBeat) {
    std::vector<synth::ClipId> inside;
    for (const auto id : piecesIn(doc, span)) {
        const auto clip = *doc.getClip(id);
        const auto cuts = cutsOf(clip, part);
        if (!cuts.overlaps)
            continue;
        const double from = cuts.atStart ? part.start : clip.startBeat;
        const double to = cuts.atEnd ? part.end : clip.startBeat + clip.lengthBeats + 1.0;
        inside.push_back(doc.splitClipAtRangeEdges(id, from, to, songSecondsPerBeat));
    }
    return inside;
}

std::vector<synth::Clip> partsOf(const synth::TimelineDoc& doc, const AudioClipSpan& span, const AudioClipSpan& part,
                                 double songSecondsPerBeat) {
    std::vector<synth::Clip> out;
    for (const auto id : piecesIn(doc, span)) {
        auto clip = *doc.getClip(id);
        const auto cuts = cutsOf(clip, part);
        if (!cuts.overlaps)
            continue;
        const double from = cuts.atStart ? part.start : clip.startBeat;
        const double to = cuts.atEnd ? part.end : clip.startBeat + clip.lengthBeats;
        clip.sourceStartSeconds += (from - clip.startBeat) * synth::clipSecondsPerBeat(clip, songSecondsPerBeat);
        clip.startBeat = from;
        clip.lengthBeats = to - from;
        out.push_back(std::move(clip));
    }
    return out;
}

juce::String glueRefusal(const synth::TimelineDoc& doc, synth::ClipId left, synth::ClipId right,
                         double songSecondsPerBeat) {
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
    if (a->muted != b->muted)
        return "Can't glue: one piece is muted and the other is not";
    if (a->fadeOutBeats > 0.0 || b->fadeInBeats > 0.0)
        return "Can't glue: there is a fade where the pieces meet";
    const double next = a->sourceStartSeconds + a->lengthBeats * synth::clipSecondsPerBeat(*a, songSecondsPerBeat);
    if (std::abs(next - b->sourceStartSeconds) > kSourceToleranceSeconds)
        return "Can't glue: the audio does not carry straight on from one piece to the next";
    return {};
}

} // namespace synth::ui::audiospan
