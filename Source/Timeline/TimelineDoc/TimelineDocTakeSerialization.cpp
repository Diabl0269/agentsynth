// Concern: the take lanes' part of the file format.
//
// "takeLanes": [{"id","name","clips"}] with the clips in the tracks' own dialect, plus "soloLane" (a lane's id) while
// one plays alone. The earlier form, "takeSets", listed whole passes and the stretches of the comp; it loads as lanes,
// pass i of every set on lane i. The comp needs nothing: its clips were always saved as the track's own.
#include "Timeline/TakeComp.h"
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"
#include "TimelineVarReaders.h"

#include <algorithm>
#include <cmath>

namespace synth::detail {

namespace {

// The old form's soloed pass, kept until its lane has an id: -1 is lane 0.
TakeLaneId oldSoloMark(int laneIndex) { return TakeLaneId{-1 - laneIndex}; }

bool readLaneClips(const juce::var& v, std::vector<Clip>& out, std::set<std::int64_t>& seenClipIds,
                   std::set<std::int64_t>& seenNoteIds) {
    const juce::Array<juce::var>* list = nullptr;
    if (!readOptionalArray(v, list))
        return false;
    if (list == nullptr)
        return true;
    if (list->size() > TimelineDoc::kMaxClipsPerTrack)
        return false;
    for (const auto& clipVar : *list) {
        Clip clip;
        if (!readClipVar(clipVar, clip, seenClipIds, seenNoteIds) || clip.assetRef.isEmpty())
            return false;
        out.push_back(std::move(clip));
    }
    std::stable_sort(out.begin(), out.end(), clipLess);
    return true;
}

bool readOldTake(const juce::var& v, int index, Clip& clip) {
    const auto* obj = v.getDynamicObject();
    return obj != nullptr && readString(obj->getProperty("assetRef"), clip.assetRef) && clip.assetRef.isNotEmpty() &&
           isValidAssetRefString(clip.assetRef) &&
           readDouble(obj->getProperty("sourceStartSeconds"), clip.sourceStartSeconds) &&
           isFiniteAtOrAfterZero(clip.sourceStartSeconds) &&
           readDouble(obj->getProperty("startBeat"), clip.startBeat) && isFiniteAtOrAfterZero(clip.startBeat) &&
           readDouble(obj->getProperty("lengthBeats"), clip.lengthBeats) && isFinitePositive(clip.lengthBeats) &&
           readOptionalString(obj->getProperty("name"), clip.name = "Take " + juce::String(index + 1));
}

bool readOldTakeSets(const juce::var& v, Track& track) {
    const juce::Array<juce::var>* sets = nullptr;
    if (!readOptionalArray(v, sets))
        return false;
    if (sets == nullptr)
        return true;
    for (const auto& setVar : *sets) {
        const auto* set = setVar.getDynamicObject();
        const auto* takes = set != nullptr ? set->getProperty("takes").getArray() : nullptr;
        int solo = -1;
        if (takes == nullptr || takes->size() > Track::kMaxTakeLanes ||
            !readOptionalInt(set->getProperty("soloTake"), solo) || solo < -1 || solo >= takes->size())
            return false;
        for (int i = 0; i < takes->size(); ++i) {
            Clip clip;
            if (!readOldTake((*takes)[i], i, clip))
                return false;
            if (i >= static_cast<int>(track.takeLanes.size()))
                track.takeLanes.push_back({{}, "Take " + juce::String(i + 1), {}});
            track.takeLanes[static_cast<size_t>(i)].clips.push_back(std::move(clip));
        }
        if (solo >= 0)
            track.soloLane = oldSoloMark(solo);
    }
    return true;
}

} // namespace

void writeTakeLanes(juce::DynamicObject& trackObj, const Track& track) {
    if (track.takeLaneHeightScale != 1.0)
        trackObj.setProperty("takeLaneHeightScale", track.takeLaneHeightScale);
    if (track.takeLanes.empty()) // left out when empty, so older files stay byte-identical
        return;
    juce::Array<juce::var> lanes;
    for (const auto& lane : track.takeLanes) {
        juce::DynamicObject::Ptr l = new juce::DynamicObject();
        l->setProperty("id", static_cast<juce::int64>(lane.id.value));
        l->setProperty("name", lane.name);
        juce::Array<juce::var> clips;
        for (const auto& clip : lane.clips)
            clips.add(writeClipVar(clip));
        l->setProperty("clips", clips);
        lanes.add(juce::var(l.get()));
    }
    trackObj.setProperty("takeLanes", lanes);
    if (track.soloLane.isValid())
        trackObj.setProperty("soloLane", static_cast<juce::int64>(track.soloLane.value));
}

bool readTakeLanes(const juce::DynamicObject& trackObj, Track& track, std::set<std::int64_t>& seenLaneIds,
                   std::set<std::int64_t>& seenClipIds, std::set<std::int64_t>& seenNoteIds) {
    const auto lanesVar = trackObj.getProperty("takeLanes");
    if (track.kind != TrackKind::Audio)
        return lanesVar.isVoid() && trackObj.getProperty("takeSets").isVoid();
    if (!readOptionalDouble(trackObj.getProperty("takeLaneHeightScale"), track.takeLaneHeightScale) ||
        !std::isfinite(track.takeLaneHeightScale))
        return false;
    track.takeLaneHeightScale =
        std::clamp(track.takeLaneHeightScale, Track::kMinTakeLaneHeightScale, Track::kMaxHeightScale);
    if (lanesVar.isVoid())
        return readOldTakeSets(trackObj.getProperty("takeSets"), track);
    const auto* lanes = lanesVar.getArray();
    if (lanes == nullptr || lanes->size() > Track::kMaxTakeLanes)
        return false;
    for (const auto& laneVar : *lanes) {
        const auto* obj = laneVar.getDynamicObject();
        TakeLane lane;
        if (obj == nullptr || !readId(obj->getProperty("id"), lane.id.value) ||
            !seenLaneIds.insert(lane.id.value).second || !readOptionalString(obj->getProperty("name"), lane.name) ||
            !readLaneClips(obj->getProperty("clips"), lane.clips, seenClipIds, seenNoteIds))
            return false;
        track.takeLanes.push_back(std::move(lane));
    }
    const auto soloVar = trackObj.getProperty("soloLane");
    if (soloVar.isVoid())
        return true;
    return readId(soloVar, track.soloLane.value) &&
           std::any_of(track.takeLanes.begin(), track.takeLanes.end(),
                       [&](const TakeLane& lane) { return lane.id == track.soloLane; });
}

namespace {
// Comps were once saved with a seam's crossfade straddling the cut; the earlier clip is trimmed back to it. Both clips
// have to be takes nobody has picked since (a pick stores its lane), overlapping by exactly the old seam, so a
// crossfade the user made by hand is left alone.
void endOldCompSeamsAtTheCut(std::vector<Track>& tracks) {
    constexpr double kEps = 1e-9;
    for (auto& track : tracks) {
        if (track.takeLanes.empty())
            continue;
        for (size_t i = 0; i + 1 < track.clips.size(); ++i) {
            auto& out = track.clips[i];
            const auto& in = track.clips[i + 1];
            const double overlap = out.startBeat + out.lengthBeats - in.startBeat;
            if (out.pickedLane.isValid() || in.pickedLane.isValid() || std::abs(overlap - kCompCrossfadeBeats) > kEps ||
                out.lengthBeats <= kCompCrossfadeBeats || !comesFromTakeLane(track, out) ||
                !comesFromTakeLane(track, in))
                continue;
            out.lengthBeats -= kCompCrossfadeBeats / 2.0;
        }
    }
}
} // namespace

void settleTakeLanes(std::vector<Track>& tracks, std::int64_t& nextLaneId, std::int64_t& nextClipId) {
    for (const auto& track : tracks)
        for (const auto& lane : track.takeLanes) {
            nextLaneId = std::max(nextLaneId, lane.id.value + 1);
            for (const auto& clip : lane.clips)
                nextClipId = std::max(nextClipId, clip.id.value + 1);
        }
    for (auto& track : tracks) {
        for (size_t i = 0; i < track.takeLanes.size(); ++i) {
            auto& lane = track.takeLanes[i];
            if (lane.id.isValid())
                continue;
            lane.id = TakeLaneId{nextLaneId++};
            if (track.soloLane == oldSoloMark(static_cast<int>(i)))
                track.soloLane = lane.id;
            for (auto& clip : lane.clips)
                clip.id = ClipId{nextClipId++};
            std::stable_sort(lane.clips.begin(), lane.clips.end(), clipLess);
        }
    }
    endOldCompSeamsAtTheCut(tracks);
}

void writeClipPickedLane(juce::DynamicObject& clipObj, const Clip& clip) {
    if (clip.pickedLane.isValid())
        clipObj.setProperty("pickedLane", static_cast<juce::int64>(clip.pickedLane.value));
}

bool readClipPickedLane(const juce::DynamicObject& clipObj, Clip& clip) {
    const auto v = clipObj.getProperty("pickedLane");
    return v.isVoid() || readId(v, clip.pickedLane.value);
}

} // namespace synth::detail
