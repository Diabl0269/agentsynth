// Concern: take comping's arithmetic (what a swipe does to the track's clips, which part of a take is playing, cutting
// a loop recording into passes) and what a track plays while a lane is soloed. See TakeComp.h.
#include "Timeline/TakeComp.h"

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>
#include <optional>

namespace synth {

namespace {
constexpr double kEps = 1e-9;
constexpr double kSamePlaceSeconds = 0.0005;

double endOf(const Clip& clip) noexcept { return clip.startBeat + clip.lengthBeats; }

bool overlaps(const Clip& a, const Clip& b) noexcept {
    return a.startBeat < endOf(b) - kEps && b.startBeat < endOf(a) - kEps;
}

// Seconds of the clip's file between two beats.
double sourceBetween(const Clip& clip, double fromBeat, double toBeat, const TakeTime& time) noexcept {
    if (clip.sourceBpm > 0.0)
        return (toBeat - fromBeat) * 60.0 / clip.sourceBpm;
    return takeSecondsBetween(fromBeat, toBeat, time.secondsPerBeat, time.map);
}

// Whether the two clips play the same moment of the same file at `beat` (inside or beside both).
bool samePlace(const Clip& a, const Clip& b, double beat, const TakeTime& time) noexcept {
    return a.assetRef.isNotEmpty() && a.assetRef == b.assetRef && a.sourceBpm == b.sourceBpm &&
           std::abs((a.sourceStartSeconds + sourceBetween(a, a.startBeat, beat, time)) -
                    (b.sourceStartSeconds + sourceBetween(b, b.startBeat, beat, time))) < kSamePlaceSeconds;
}

void setStart(Clip& clip, double startBeat, const TakeTime& time) noexcept {
    const double end = endOf(clip);
    clip.sourceStartSeconds =
        std::max(0.0, clip.sourceStartSeconds + sourceBetween(clip, clip.startBeat, startBeat, time));
    clip.startBeat = startBeat;
    clip.lengthBeats = end - startBeat;
}

// `clip` cut down to [fromBeat, toBeat); an edge that was cut loses its fade.
Clip sliceOf(Clip clip, double fromBeat, double toBeat, const TakeTime& time) {
    if (toBeat < endOf(clip) - kEps) {
        clip.lengthBeats = toBeat - clip.startBeat;
        clip.fadeOutBeats = 0.0;
        clip.fadeOutCurve = 0.0;
    }
    if (fromBeat > clip.startBeat + kEps) {
        setStart(clip, fromBeat, time);
        clip.fadeInBeats = 0.0;
        clip.fadeInCurve = 0.0;
    }
    return clip;
}

// Already playing this stretch from this lane, and nothing else with it but the next seam's lead-in.
bool playsAlready(const std::vector<Clip>& played, const Clip& take, TakeLaneId lane, double from, double to,
                  const TakeTime& time) {
    double reached = from;
    for (const auto& clip : played) {
        if (endOf(clip) <= from + kEps || clip.startBeat >= to - kCompCrossfadeBeats - kEps)
            continue;
        if (clip.muted || clip.gainDb != take.gainDb || clip.pitchSemitones != take.pitchSemitones ||
            clip.pickedLane != lane || clip.startBeat > reached + kEps || !samePlace(clip, take, clip.startBeat, time))
            return false;
        reached = std::max(reached, endOf(clip));
    }
    return reached >= to - kCompCrossfadeBeats - kEps;
}

// What is left of the played clips around a cleared stretch, and how much sound the later side has under the cut.
struct Cleared {
    std::vector<Clip> clips;
    double roomAfter = 0.0;
};

// A piece no longer than a crossfade is what an earlier seam left reaching over the cut, so it goes too.
Cleared clearStretch(const std::vector<Clip>& played, double from, double to, const TakeTime& time,
                     const std::function<ClipId()>& freshId) {
    Cleared out;
    for (const auto& clip : played) {
        if (endOf(clip) <= from + kEps || clip.startBeat >= to - kEps) {
            out.clips.push_back(clip);
            continue;
        }
        const bool before = from - clip.startBeat > kCompCrossfadeBeats + kEps;
        const bool after = endOf(clip) - to > kCompCrossfadeBeats + kEps;
        if (before)
            out.clips.push_back(sliceOf(clip, clip.startBeat, from, time));
        if (after) {
            auto piece = sliceOf(clip, to, endOf(clip), time);
            if (before)
                piece.id = freshId();
            out.clips.push_back(std::move(piece));
            out.roomAfter = std::max(out.roomAfter, to - clip.startBeat);
        }
    }
    return out;
}

bool joins(const Clip& a, const Clip& b, double beat, const TakeTime& time) noexcept {
    return !a.muted && !b.muted && a.gainDb == b.gainDb && a.pitchSemitones == b.pitchSemitones &&
           a.pickedLane == b.pickedLane && samePlace(a, b, beat, time);
}

// How far before a seam the later clip comes in. The crossfade ends at the seam: past it the earlier take would be
// heard starting its next note, and the later one would have its own first note faded. Never before the later clip's
// own sound, never more than half of either clip.
double seamLead(const Clip& earlier, const Clip& later, double room) noexcept {
    return std::max(0.0, std::min({kCompCrossfadeBeats, room, earlier.lengthBeats / 2.0, later.lengthBeats / 2.0}));
}

// Puts `piece`, a stretch of `take`, into the cleared place: joined to a neighbour that plays on in the same file,
// else the later of the two starts a little early so they crossfade up to the seam.
void placePiece(Cleared& cleared, Clip piece, const Clip& take, const TakeTime& time) {
    const double from = piece.startBeat;
    const double to = endOf(piece);
    auto& clips = cleared.clips;
    const auto neighbour = [&](auto&& touches) {
        return std::find_if(clips.begin(), clips.end(), [&](const Clip& c) { return !c.muted && touches(c); });
    };
    if (const auto it = neighbour([&](const Clip& c) { return std::abs(endOf(c) - from) <= kEps; });
        it != clips.end()) {
        if (joins(*it, piece, from, time)) {
            auto whole = *it;
            whole.lengthBeats = to - whole.startBeat;
            whole.fadeOutBeats = piece.fadeOutBeats;
            piece = std::move(whole);
            clips.erase(it);
        } else {
            setStart(piece, from - seamLead(*it, piece, from - take.startBeat), time);
        }
    }
    if (const auto it = neighbour([&](const Clip& c) { return std::abs(c.startBeat - to) <= kEps; });
        it != clips.end()) {
        if (joins(*it, piece, to, time)) {
            piece.lengthBeats = endOf(*it) - piece.startBeat;
            piece.fadeOutBeats = it->fadeOutBeats;
            clips.erase(it);
        } else {
            setStart(*it, to - seamLead(piece, *it, cleared.roomAfter), time);
        }
    }
    clips.push_back(std::move(piece));
}

bool startsBefore(const Clip& a, const Clip& b) noexcept { return a.startBeat < b.startBeat; }

// The stretches where a clip of the lane holds what `played` plays. A muted take claims nothing: it is never lit.
std::vector<LitSpan> matchesIn(const TakeLane& lane, const Clip& played, const TakeTime& time) {
    std::vector<LitSpan> out;
    for (const auto& take : lane.clips) {
        const LitSpan span{std::max(played.startBeat, take.startBeat), std::min(endOf(played), endOf(take))};
        if (!take.muted && overlaps(played, take) && samePlace(played, take, span.startBeat, time))
            out.push_back(span);
    }
    return out;
}

std::vector<LitSpan> without(const std::vector<LitSpan>& spans, const LitSpan& taken) {
    std::vector<LitSpan> out;
    for (const auto& span : spans) {
        if (std::min(span.endBeat, taken.startBeat) > span.startBeat + kEps)
            out.push_back({span.startBeat, std::min(span.endBeat, taken.startBeat)});
        if (std::max(span.startBeat, taken.endBeat) < span.endBeat - kEps)
            out.push_back({std::max(span.startBeat, taken.endBeat), span.endBeat});
    }
    return out;
}

// What is left of `span` for `lane` once the lanes that come before it have taken theirs: the one `played` was picked
// from, then the track's order.
std::vector<LitSpan> unclaimed(const Track& track, const TakeLane& lane, const Clip& played, LitSpan span,
                               const TakeTime& time) {
    std::vector<LitSpan> left{span};
    if (lane.id == played.pickedLane)
        return left;
    bool earlier = true;
    for (const auto& other : track.takeLanes) {
        if (other.id == lane.id)
            earlier = false;
        else if (earlier || other.id == played.pickedLane)
            for (const auto& taken : matchesIn(other, played, time))
                left = without(left, taken);
    }
    return left;
}
} // namespace

bool compInto(std::vector<Clip>& played, const std::vector<Clip>& lane, TakeLaneId laneId, double fromBeat,
              double toBeat, const TakeTime& time, const std::function<ClipId()>& freshId) {
    bool changed = false;
    for (const auto& take : lane) {
        const double from = std::max(fromBeat, take.startBeat);
        const double to = std::min(toBeat, endOf(take));
        if (to - from <= kEps || playsAlready(played, take, laneId, from, to, time))
            continue;
        auto piece = sliceOf(take, from, to, time);
        piece.id = freshId();
        piece.muted = false;
        piece.linkGroup = 0;
        piece.pickedLane = laneId;
        auto cleared = clearStretch(played, from, to, time, freshId);
        placePiece(cleared, std::move(piece), take, time);
        std::stable_sort(cleared.clips.begin(), cleared.clips.end(), startsBefore);
        played = std::move(cleared.clips);
        changed = true;
    }
    return changed;
}

void settlePickedLanes(const Track& track, std::vector<Clip>& played, const TakeTime& time) {
    for (auto& clip : played) {
        const TakeLane* first = nullptr;
        bool stands = false;
        for (const auto& lane : track.takeLanes) {
            if (matchesIn(lane, clip, time).empty())
                continue;
            first = first != nullptr ? first : &lane;
            stands |= lane.id == clip.pickedLane;
        }
        if (!stands && first != nullptr)
            clip.pickedLane = first->id;
    }
}

std::vector<LitSpan> litSpansOf(const Track& track, const TakeLane& lane, const Clip& clip, const TakeTime& time) {
    if (track.soloLane.isValid())
        return lane.id == track.soloLane && !clip.muted ? std::vector<LitSpan>{{clip.startBeat, endOf(clip)}}
                                                        : std::vector<LitSpan>{};
    std::vector<LitSpan> out;
    for (const auto& played : track.clips) {
        if (played.muted || !overlaps(played, clip))
            continue;
        const LitSpan span{std::max(played.startBeat, clip.startBeat), std::min(endOf(played), endOf(clip))};
        if (!samePlace(played, clip, span.startBeat, time))
            continue;
        for (const auto& own : unclaimed(track, lane, played, span, time)) {
            if (!out.empty() && own.startBeat <= out.back().endBeat + kEps)
                out.back().endBeat = std::max(out.back().endBeat, own.endBeat);
            else
                out.push_back(own);
        }
    }
    return out;
}

bool comesFromTakeLane(const Track& track, const Clip& clip) noexcept {
    if (clip.assetRef.isEmpty())
        return false;
    for (const auto& lane : track.takeLanes)
        for (const auto& take : lane.clips)
            if (take.assetRef == clip.assetRef && overlaps(take, clip))
                return true;
    return false;
}

double takeSecondsBetween(double fromBeat, double toBeat, double secondsPerBeat, const TempoMapData* map) noexcept {
    if (map != nullptr && map->hasTempoChanges())
        return map->secondsFromBeat(toBeat) - map->secondsFromBeat(fromBeat);
    return (toBeat - fromBeat) * secondsPerBeat;
}

// The cuts are measured in file time. At one tempo that is beats times a constant, so the arithmetic stays in beats;
// under a tempo change it runs in seconds, because every pass plays the loop's own tempo while the clip's length in
// beats was laid out along the song past the loop end. Only a pass that is not one whole loop is turned back to beats.
std::vector<PassSpan> splitIntoPasses(double clipStartBeat, double clipLengthBeats, double sourceStartSeconds,
                                      bool looping, double loopStartBeat, double loopEndBeat, double secondsPerBeat,
                                      double minLengthBeats, const TempoMapData* map,
                                      const std::function<bool(double)>& wrapsAt) {
    const PassSpan whole{clipStartBeat, clipLengthBeats, sourceStartSeconds};
    if (!looping || !(loopEndBeat > loopStartBeat) || clipStartBeat >= loopEndBeat)
        return {whole};
    const auto* varying = map != nullptr && map->hasTempoChanges() ? map : nullptr;
    const auto amountBetween = [varying](double from, double to) {
        return varying != nullptr ? varying->secondsFromBeat(to) - varying->secondsFromBeat(from) : to - from;
    };
    const auto sourceAfter = [&](double amount) {
        return sourceStartSeconds + (varying != nullptr ? amount : amount * secondsPerBeat);
    };
    const auto beatsFromLoopStart = [&](double amount) {
        return varying != nullptr
                   ? varying->beatFromSeconds(varying->secondsFromBeat(loopStartBeat) + amount) - loopStartBeat
                   : amount;
    };
    const auto wraps = [&](double amount) { return !wrapsAt || wrapsAt(sourceAfter(amount)); };

    const double total = amountBetween(clipStartBeat, clipStartBeat + clipLengthBeats);
    const double first = amountBetween(clipStartBeat, loopEndBeat);
    if (total <= first + kEps || !wraps(first))
        return {whole};
    std::vector<PassSpan> out;
    out.push_back({clipStartBeat, loopEndBeat - clipStartBeat, sourceStartSeconds});
    double consumed = first;
    const double loop = amountBetween(loopStartBeat, loopEndBeat);
    while (total - consumed > kEps) {
        const double left = total - consumed;
        const bool runsOn = left > loop + kEps && !wraps(consumed + loop);
        const bool wholeLoop = !runsOn && left >= loop;
        const double length = wholeLoop ? loopEndBeat - loopStartBeat : beatsFromLoopStart(left);
        if (length >= minLengthBeats)
            out.push_back({loopStartBeat, length, sourceAfter(consumed)});
        consumed += wholeLoop ? loop : left;
    }
    return out.size() > 1 ? out : std::vector<PassSpan>{whole};
}

bool silencedBySoloLane(const Track& track, const Clip& clip) noexcept {
    if (!track.soloLane.isValid())
        return false;
    if (comesFromTakeLane(track, clip))
        return true;
    for (const auto& lane : track.takeLanes)
        if (lane.id == track.soloLane)
            return std::any_of(lane.clips.begin(), lane.clips.end(),
                               [&](const Clip& take) { return !take.muted && overlaps(take, clip); });
    return false;
}

const std::vector<Clip>& rowClipsOf(const Track& track, const Clip& clip) noexcept {
    for (const auto& lane : track.takeLanes)
        for (const auto& other : lane.clips)
            if (other.id == clip.id)
                return lane.clips;
    return track.clips;
}

juce::String clipLabelOf(const Track& track, const Clip& clip) {
    if (silencedBySoloLane(track, clip))
        for (const auto& lane : track.takeLanes)
            if (lane.id == track.soloLane)
                return lane.name + " (solo)";
    return clip.name;
}

std::vector<Clip> clipsAsPlayed(const Track& track) {
    std::vector<Clip> out;
    for (const auto& clip : track.clips)
        if (!silencedBySoloLane(track, clip))
            out.push_back(clip);
    for (const auto& lane : track.takeLanes)
        if (track.soloLane.isValid() && lane.id == track.soloLane) {
            out.insert(out.end(), lane.clips.begin(), lane.clips.end());
            std::stable_sort(out.begin(), out.end(), startsBefore);
        }
    return out;
}

namespace {

// The lanes the passes go to, one each, going down from `first`: a lane with nothing in the pass's bars, else a new
// one (an invalid id). At the lane cap the oldest passes are left without one.
std::vector<TakeLaneId> lanesForTakes(const Track& track, const std::vector<Take>& takes, size_t first) {
    std::vector<TakeLaneId> out;
    size_t at = first;
    for (const auto& take : takes) {
        const auto isFree = [&](const TakeLane& lane) {
            return std::none_of(lane.clips.begin(), lane.clips.end(), [&](const Clip& c) {
                return c.startBeat < take.endBeat() - kEps && take.startBeat < endOf(c) - kEps;
            });
        };
        while (at < track.takeLanes.size() && !isFree(track.takeLanes[at]))
            ++at;
        out.push_back(at < track.takeLanes.size() ? track.takeLanes[at].id : TakeLaneId{});
        ++at;
    }
    return out;
}

} // namespace

bool addTakes(TimelineDoc& doc, TrackId trackId, std::vector<Take> takes, const TakeTime& time, TakeLaneId firstLane) {
    const auto* track = doc.getTrack(trackId);
    if (track == nullptr || track->kind != TrackKind::Audio || track->freeze.active() || takes.empty())
        return false;
    for (const auto& take : takes)
        if (take.assetRef.isEmpty() || !TimelineDoc::isValidAssetRef(take.assetRef) || !(take.lengthBeats > 0.0) ||
            !(take.startBeat >= 0.0) || !(take.sourceStartSeconds >= 0.0))
            return false;
    size_t first = 0;
    for (size_t i = 0; i < track->takeLanes.size(); ++i)
        if (track->takeLanes[i].id == firstLane)
            first = i;
    auto lanes = lanesForTakes(*track, takes, first);
    const auto fresh = (size_t)std::count(lanes.begin(), lanes.end(), TakeLaneId{});
    const auto room = (size_t)Track::kMaxTakeLanes - track->takeLanes.size();
    if (fresh > room) {
        const auto extra = (std::ptrdiff_t)std::min(fresh - room, takes.size());
        takes.erase(takes.begin(), takes.begin() + extra); // the oldest passes
        lanes.erase(lanes.end() - extra, lanes.end());
    }
    if (takes.empty())
        return false;

    TimelineDoc::NotificationBatch batch(doc);
    for (size_t i = 0; i < takes.size(); ++i) {
        const auto lane = lanes[i].isValid() ? lanes[i] : doc.addTakeLane(trackId);
        const auto* row = doc.getTakeLane(lane);
        const auto id = row != nullptr ? doc.addClip({trackId, lane}, takes[i].startBeat, takes[i].lengthBeats,
                                                     takes[i].name.isNotEmpty() ? takes[i].name : row->name)
                                       : ClipId{};
        if (!id.isValid() || !doc.setClipAsset(id, takes[i].assetRef, takes[i].sourceStartSeconds))
            continue;
        doc.playTakeClip(id, true, time.secondsPerBeat, time.map);
    }
    return true;
}

bool toggleSoloLane(TimelineDoc& doc, TakeLaneId lane) {
    const auto* track = doc.getTrackForTakeLane(lane);
    return track != nullptr && doc.setSoloTakeLane(track->id, track->soloLane == lane ? TakeLaneId{} : lane);
}

} // namespace synth
