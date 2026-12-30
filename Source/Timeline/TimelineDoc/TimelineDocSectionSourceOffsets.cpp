// Concern: sections - where each repeat of an audio clip reads its file when the repeats play at different tempos.
//
// Stamping copies the edited placement onto its siblings, but a source offset made by cutting is a number of seconds
// at the tempo of the placement that was cut. The old content of both placements tells what the edit did to the offset:
// left alone (the sibling keeps its own), advanced by the time between the old start and the new one (the sibling
// advances by its own time over the same beats), or anything else (copied as it is).
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"
#include "Transport/TempoMap.h"

#include <algorithm>
#include <cmath>

namespace synth {

namespace {

constexpr double kBeatTolerance = 1e-9;
constexpr double kSecondTolerance = 1e-6;

const std::vector<Clip>* clipsOn(const PlacementContent& content, std::int64_t trackId) {
    const auto found = content.clips.find(trackId);
    return found != content.clips.end() ? &found->second : nullptr;
}

// What `clip` was before the edit: itself, or for a new piece of a cut the clip of the same file it was cut from.
const Clip* formerOf(const Clip& clip, const std::vector<Clip>& old) {
    for (const auto& was : old)
        if (was.id == clip.id && was.assetRef == clip.assetRef)
            return &was;
    for (const auto& was : old)
        if (was.assetRef == clip.assetRef && clip.startBeat >= was.startBeat - kBeatTolerance &&
            clip.startBeat < was.startBeat + was.lengthBeats - kBeatTolerance)
            return &was;
    return nullptr;
}

const Clip* counterpartOf(const Clip& former, const std::vector<Clip>& target) {
    for (const auto& clip : target)
        if (clip.assetRef == former.assetRef && std::abs(clip.startBeat - former.startBeat) <= kBeatTolerance &&
            std::abs(clip.lengthBeats - former.lengthBeats) <= kBeatTolerance)
            return &clip;
    return nullptr;
}

} // namespace

void TimelineDoc::noteSyncTempo(const TempoMapData* map) {
    if (map != nullptr && map->hasTempoChanges())
        pendingSyncTempo = std::make_shared<const TempoMapData>(*map);
}

PlacementContent TimelineDoc::contentForSibling(const PlacementContent& wanted, TrackId track, PlacementId source,
                                                PlacementId target) const {
    PlacementContent result; // only this track's slice, which is all stamping reads
    for (const auto& owner : tracks)
        if (owner.id == track)
            detail::copyTrackSlice(owner, wanted, result);
    const auto sourceCache = sectionContentCache.find(source.value);
    const auto targetCache = sectionContentCache.find(target.value);
    const auto found = result.clips.find(track.value);
    if (found == result.clips.end() || sourceCache == sectionContentCache.end() ||
        targetCache == sectionContentCache.end())
        return result;
    const auto* oldSource = clipsOn(sourceCache->second, track.value);
    const auto* oldTarget = clipsOn(targetCache->second, track.value);
    if (oldSource == nullptr || oldTarget == nullptr)
        return result;
    const double sourceStart = getPlacement(source)->startBeat;
    const double targetStart = getPlacement(target)->startBeat;
    for (auto& clip : found->second) {
        if (clip.assetRef.isEmpty() || clip.sourceBpm > 0.0) // a warped clip's offset counts in its own tempo
            continue;
        const auto* former = formerOf(clip, *oldSource);
        const auto* held = former != nullptr ? counterpartOf(*former, *oldTarget) : nullptr;
        if (held == nullptr)
            continue;
        const double advanced = clip.sourceStartSeconds - former->sourceStartSeconds;
        const auto secondsAt = [&](double placementStart) {
            return pendingSyncTempo->secondsFromBeat(placementStart + clip.startBeat) -
                   pendingSyncTempo->secondsFromBeat(placementStart + former->startBeat);
        };
        if (std::abs(advanced) <= kSecondTolerance)
            clip.sourceStartSeconds = held->sourceStartSeconds;
        else if (pendingSyncTempo != nullptr && std::abs(advanced - secondsAt(sourceStart)) <= kSecondTolerance)
            clip.sourceStartSeconds = std::max(0.0, held->sourceStartSeconds + secondsAt(targetStart));
    }
    return result;
}

} // namespace synth
