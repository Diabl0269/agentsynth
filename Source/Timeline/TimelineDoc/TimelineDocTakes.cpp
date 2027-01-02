// Concern: take lanes on a track: the lanes themselves, the rows that hold clips, and the one edit that makes a lane's
// audio play on the track. A lane's clips are edited by the same calls as a track's (TimelineDocClips.cpp).
#include "Timeline/TakeComp.h"
#include "TimelineDoc.h"
#include "TimelineDocInternal.h"

#include <algorithm>
#include <cmath>

namespace synth {

using namespace detail;

// ----------------------------------------------------------------------- rows --

const std::vector<Clip>* TimelineDoc::getRowClips(ClipRow row) const {
    if (!row.isLane()) {
        const auto* track = findTrack(row.track);
        return track != nullptr ? &track->clips : nullptr;
    }
    const auto* lane = getTakeLane(row.lane);
    return lane != nullptr ? &lane->clips : nullptr;
}

std::vector<Clip>* TimelineDoc::editableRow(ClipRow row) {
    const auto* track = findTrack(row.track);
    if (track == nullptr || track->freeze.active())
        return nullptr;
    return const_cast<std::vector<Clip>*>(getRowClips(row));
}

std::vector<ClipRow> TimelineDoc::allRows() const {
    std::vector<ClipRow> rows;
    for (const auto& track : tracks) {
        rows.emplace_back(track.id);
        for (const auto& lane : track.takeLanes)
            rows.emplace_back(track.id, lane.id);
    }
    return rows;
}

// ---------------------------------------------------------------------- lanes --

const Track* TimelineDoc::getTrackForTakeLane(TakeLaneId id) const {
    if (id.isValid())
        for (const auto& track : tracks)
            for (const auto& lane : track.takeLanes)
                if (lane.id == id)
                    return &track;
    return nullptr;
}

const TakeLane* TimelineDoc::getTakeLane(TakeLaneId id) const {
    if (const auto* track = getTrackForTakeLane(id))
        for (const auto& lane : track->takeLanes)
            if (lane.id == id)
                return &lane;
    return nullptr;
}

TakeLane* TimelineDoc::findTakeLane(TakeLaneId id, Track** ownerOut) {
    const auto* owner = getTrackForTakeLane(id);
    if (owner == nullptr || owner->freeze.active())
        return nullptr;
    if (ownerOut != nullptr)
        *ownerOut = const_cast<Track*>(owner);
    return const_cast<TakeLane*>(getTakeLane(id));
}

namespace {
// "Take N", one past the highest number in use, so a removed or moved lane never leaves two of a name.
juce::String freshTakeName(const Track& track) {
    int highest = 0;
    for (const auto& lane : track.takeLanes)
        if (lane.name.startsWith("Take ") && lane.name.substring(5).containsOnly("0123456789"))
            highest = std::max(highest, lane.name.substring(5).getIntValue());
    return "Take " + juce::String(highest + 1);
}

std::ptrdiff_t indexIn(const std::vector<TakeLane>& lanes, TakeLaneId id) {
    return std::find_if(lanes.begin(), lanes.end(), [id](const TakeLane& lane) { return lane.id == id; }) -
           lanes.begin();
}
} // namespace

TakeLaneId TimelineDoc::addTakeLane(TrackId trackId, const juce::String& name, int index) {
    auto* track = findTrack(trackId);
    if (track == nullptr || track->kind != TrackKind::Audio || track->freeze.active() ||
        static_cast<int>(track->takeLanes.size()) >= Track::kMaxTakeLanes)
        return {};
    return applyMutation([&] {
        const auto given = name.trim();
        TakeLane lane{TakeLaneId{nextLaneId++}, given.isNotEmpty() ? given : freshTakeName(*track), {}};
        const auto count = static_cast<int>(track->takeLanes.size());
        const auto at = index < 0 ? count : std::min(index, count);
        return track->takeLanes.insert(track->takeLanes.begin() + at, std::move(lane))->id;
    });
}

ClipRow TimelineDoc::settleRow(ClipRow row) {
    if (!row.isNewLane())
        return row;
    const auto lane = addTakeLane(row.track);
    return lane.value != 0 ? ClipRow{row.track, lane} : row;
}

bool TimelineDoc::removeTakeLane(TakeLaneId id) {
    Track* track = nullptr;
    if (findTakeLane(id, &track) == nullptr)
        return false;
    return applyMutation([&] {
        track->takeLanes.erase(track->takeLanes.begin() + indexIn(track->takeLanes, id));
        if (track->soloLane == id)
            track->soloLane = {};
        return true;
    });
}

bool TimelineDoc::moveTakeLane(TakeLaneId id, int newIndex) {
    Track* track = nullptr;
    if (findTakeLane(id, &track) == nullptr)
        return false;
    auto& lanes = track->takeLanes;
    const auto from = indexIn(lanes, id);
    const auto to = static_cast<std::ptrdiff_t>(std::clamp(newIndex, 0, static_cast<int>(lanes.size()) - 1));
    if (from == to)
        return false;
    return applyMutation([&] {
        if (from < to)
            std::rotate(lanes.begin() + from, lanes.begin() + from + 1, lanes.begin() + to + 1);
        else
            std::rotate(lanes.begin() + to, lanes.begin() + from, lanes.begin() + from + 1);
        return true;
    });
}

bool TimelineDoc::setTakeLaneName(TakeLaneId id, const juce::String& name) {
    const auto trimmed = name.trim();
    auto* lane = findTakeLane(id);
    if (lane == nullptr || trimmed.isEmpty())
        return false;
    if (lane->name == trimmed)
        return true;
    return applyMutation([&] {
        lane->name = trimmed;
        return true;
    });
}

TakeLaneId TimelineDoc::duplicateTakeLane(TakeLaneId id) {
    Track* track = nullptr;
    const auto* lane = findTakeLane(id, &track);
    if (lane == nullptr || static_cast<int>(track->takeLanes.size()) >= Track::kMaxTakeLanes)
        return {};
    return applyMutation([&] {
        TakeLane copy{TakeLaneId{nextLaneId++}, freshTakeName(*track), lane->clips};
        for (auto& clip : copy.clips)
            clip.id = ClipId{nextClipId++};
        const auto at = track->takeLanes.begin() + indexIn(track->takeLanes, id) + 1;
        return track->takeLanes.insert(at, std::move(copy))->id;
    });
}

bool TimelineDoc::setSoloTakeLane(TrackId trackId, TakeLaneId lane) {
    auto* track = findTrack(trackId);
    if (track == nullptr || track->freeze.active())
        return false;
    if (lane.isValid() && getTrackForTakeLane(lane) != track)
        return false;
    if (track->soloLane == lane)
        return false;
    return applyMutation([&] {
        track->soloLane = lane;
        return true;
    });
}

bool TimelineDoc::setTakeLaneHeightScale(TrackId trackId, double scale) {
    auto* track = findTrack(trackId);
    if (track == nullptr || track->kind != TrackKind::Audio || !std::isfinite(scale))
        return false;
    const double clamped = std::clamp(scale, Track::kMinTakeLaneHeightScale, Track::kMaxHeightScale);
    if (track->takeLaneHeightScale == clamped)
        return false;
    return applyMutation([&] {
        track->takeLaneHeightScale = clamped;
        return true;
    });
}

bool TimelineDoc::clearTakeLanes(TrackId trackId) {
    auto* track = findTrack(trackId);
    if (track == nullptr || track->freeze.active() || track->takeLanes.empty())
        return false;
    return applyMutation([&] {
        track->takeLanes.clear();
        track->soloLane = {};
        return true;
    });
}

bool TimelineDoc::setClipPickedLane(ClipId id, TakeLaneId lane) {
    auto* clip = findClip(id);
    if (clip == nullptr || getRowForClip(id).isLane())
        return false;
    if (clip->pickedLane == lane)
        return true;
    return applyMutation([&] {
        clip->pickedLane = lane;
        return true;
    });
}

// ----------------------------------------------------------------------- comp --

// The one writer of a comp: `takes` over [fromBeat, toBeat) into `played`, with `kept` beside it untouched.
bool TimelineDoc::replacePlayedClips(Track& track, const std::vector<Clip>& kept, std::vector<Clip> played,
                                     const std::vector<Clip>& takes, TakeLaneId lane, double fromBeat, double toBeat,
                                     double secondsPerBeat, const TempoMapData* map) {
    if (!isFiniteAtOrAfterZero(fromBeat) || !std::isfinite(toBeat) || !(toBeat > fromBeat) ||
        !isFinitePositive(secondsPerBeat))
        return false;
    const auto firstFreshId = nextClipId;
    const TakeTime time{secondsPerBeat, map};
    settlePickedLanes(track, played, time);
    const bool changed = compInto(played, takes, lane, fromBeat, toBeat, time, [this] { return ClipId{nextClipId++}; });
    if (!changed || static_cast<int>(played.size() + kept.size()) > kMaxClipsPerTrack) {
        nextClipId = firstFreshId;
        return false;
    }
    return applyMutation([&] {
        played.insert(played.end(), kept.begin(), kept.end());
        std::stable_sort(played.begin(), played.end(), clipLess);
        track.clips = std::move(played);
        return true;
    });
}

bool TimelineDoc::compTakeLane(TakeLaneId id, double fromBeat, double toBeat, double secondsPerBeat,
                               const TempoMapData* map) {
    Track* track = nullptr;
    const auto* lane = findTakeLane(id, &track);
    return lane != nullptr &&
           replacePlayedClips(*track, {}, track->clips, lane->clips, id, fromBeat, toBeat, secondsPerBeat, map);
}

bool TimelineDoc::playTakeClip(ClipId id, bool keepOwnClips, double secondsPerBeat, const TempoMapData* map) {
    const auto row = getRowForClip(id);
    Track* track = nullptr;
    if (!row.isLane() || findTakeLane(row.lane, &track) == nullptr)
        return false;
    const Clip take = *getClip(id);
    std::vector<Clip> kept;
    std::vector<Clip> played;
    for (const auto& clip : track->clips)
        (keepOwnClips && !comesFromTakeLane(*track, clip) ? kept : played).push_back(clip);
    return replacePlayedClips(*track, kept, std::move(played), {take}, row.lane, take.startBeat,
                              take.startBeat + take.lengthBeats, secondsPerBeat, map);
}

} // namespace synth
