// Concern: take comping's pure arithmetic (painting a comp, the clips that play it, cutting a loop recording into
// passes) and the three document operations built on it. See TakeComp.h.
#include "Timeline/TakeComp.h"

#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "Transport/TempoMap.h"
#include <algorithm>
#include <cmath>

namespace synth {

namespace {
constexpr double kEps = 1e-9;

bool finiteRange(double a, double b) noexcept { return std::isfinite(a) && std::isfinite(b) && b > a; }

// Neighbours of the same take join into one stretch, and a sliver too short to hold is dropped.
std::vector<CompSegment> tidy(std::vector<CompSegment> in) {
    std::vector<CompSegment> out;
    for (const auto& seg : in) {
        if (seg.endBeat - seg.startBeat <= kEps)
            continue;
        if (!out.empty() && out.back().take == seg.take && std::abs(out.back().endBeat - seg.startBeat) <= kEps)
            out.back().endBeat = seg.endBeat;
        else
            out.push_back(seg);
    }
    return out;
}

const TakeSet* findSet(const TimelineDoc& doc, TrackId track, int setId) {
    const auto* t = doc.getTrack(track);
    if (t == nullptr)
        return nullptr;
    for (const auto& set : t->takeSets)
        if (set.id == setId)
            return &set;
    return nullptr;
}

// Replaces what the track plays for `set` with the clips of its current comp. Callers hold a NotificationBatch.
void rematerialise(TimelineDoc& doc, TrackId track, const TakeSet& set, double secondsPerBeat,
                   const TempoMapData* map) {
    std::vector<ClipId> stale;
    if (const auto* t = doc.getTrack(track))
        for (const auto& clip : t->clips)
            if (isCompClipOf(set, clip.assetRef, clip.startBeat))
                stale.push_back(clip.id);
    for (const auto id : stale)
        doc.removeClip(id);
    for (const auto& spec : compClips(set, secondsPerBeat, map)) {
        const auto& take = set.takes[(size_t)spec.take];
        const auto id = doc.addClip(track, spec.startBeat, spec.lengthBeats,
                                    take.name.isNotEmpty() ? take.name : "Take " + juce::String(spec.take + 1));
        if (id.isValid())
            doc.setClipAsset(id, take.assetRef, spec.sourceStartSeconds);
    }
}
} // namespace

std::vector<CompSegment> paintComp(const std::vector<CompSegment>& comp, const std::vector<Take>& takes,
                                   double fromBeat, double toBeat, int take) {
    if (take < 0 || take >= (int)takes.size() || !finiteRange(fromBeat, toBeat))
        return comp;
    const auto& span = takes[(size_t)take];
    const double a = std::max(fromBeat, span.startBeat);
    const double b = std::min(toBeat, span.endBeat());
    if (b - a <= kEps)
        return comp;
    std::vector<CompSegment> out;
    bool placed = false;
    for (const auto& seg : comp) {
        if (seg.endBeat <= a + kEps || seg.startBeat >= b - kEps) {
            if (!placed && seg.startBeat >= b - kEps) {
                out.push_back({a, b, take});
                placed = true;
            }
            out.push_back(seg);
            continue;
        }
        if (seg.startBeat < a - kEps)
            out.push_back({seg.startBeat, a, seg.take});
        if (!placed) {
            out.push_back({a, b, take});
            placed = true;
        }
        if (seg.endBeat > b + kEps)
            out.push_back({b, seg.endBeat, seg.take});
    }
    if (!placed)
        out.push_back({a, b, take});
    out = tidy(std::move(out));
    return out == comp ? comp : out;
}

std::vector<CompSegment> initialComp(const std::vector<Take>& takes) {
    std::vector<CompSegment> comp;
    for (int i = 0; i < (int)takes.size(); ++i)
        comp = paintComp(comp, takes, takes[(size_t)i].startBeat, takes[(size_t)i].endBeat(), i);
    return comp;
}

double takeSecondsBetween(double fromBeat, double toBeat, double secondsPerBeat, const TempoMapData* map) noexcept {
    if (map != nullptr && map->hasTempoChanges())
        return map->secondsFromBeat(toBeat) - map->secondsFromBeat(fromBeat);
    return (toBeat - fromBeat) * secondsPerBeat;
}

std::vector<CompClip> compClips(const TakeSet& set, double secondsPerBeat, const TempoMapData* map) {
    std::vector<CompClip> out;
    const auto n = set.comp.size();
    // Half the crossfade at the seam after segment i; 0 when the next stretch is not an adjacent other take, or when
    // either take has no audio on its far side of the seam.
    const auto seamHalf = [&](size_t i) {
        if (i + 1 >= n)
            return 0.0;
        const auto& a = set.comp[i];
        const auto& b = set.comp[i + 1];
        if (a.take == b.take || std::abs(a.endBeat - b.startBeat) > kEps)
            return 0.0;
        const double room = std::min({a.endBeat - a.startBeat, b.endBeat - b.startBeat}) / 4.0;
        const double audio = std::min(set.takes[(size_t)a.take].endBeat() - a.endBeat,
                                      b.startBeat - set.takes[(size_t)b.take].startBeat);
        return std::max(0.0, std::min({kCompCrossfadeBeats / 2.0, room, audio}));
    };
    for (size_t i = 0; i < n; ++i) {
        const auto& seg = set.comp[i];
        const auto& take = set.takes[(size_t)seg.take];
        const double start = seg.startBeat - (i > 0 ? seamHalf(i - 1) : 0.0);
        const double end = seg.endBeat + seamHalf(i);
        out.push_back({start, end - start,
                       take.sourceStartSeconds + takeSecondsBetween(take.startBeat, start, secondsPerBeat, map),
                       seg.take});
    }
    return out;
}

int takeAtBeat(const TakeSet& set, double beat) noexcept {
    for (const auto& seg : set.comp)
        if (beat >= seg.startBeat && beat < seg.endBeat)
            return seg.take;
    return -1;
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

bool isCompClipOf(const TakeSet& set, const juce::String& assetRef, double startBeat) noexcept {
    if (startBeat < set.startBeat() - kCompCrossfadeBeats - kEps || startBeat > set.endBeat() + kEps)
        return false;
    return std::any_of(set.takes.begin(), set.takes.end(), [&](const Take& t) { return t.assetRef == assetRef; });
}

const TakeSet* soloedSetOf(const Track& track, const Clip& clip) noexcept {
    for (const auto& set : track.takeSets)
        if (set.soloTake >= 0 && isCompClipOf(set, clip.assetRef, clip.startBeat))
            return &set;
    return nullptr;
}

juce::String takeClipName(const TakeSet& set, int take) {
    const auto& name = set.takes[(size_t)take].name;
    return name.isNotEmpty() ? name : "Take " + juce::String(take + 1);
}

Clip soloClipOf(const Track& track, const TakeSet& set) {
    const auto& take = set.takes[(size_t)set.soloTake];
    Clip out;
    const Clip* first = nullptr;
    const Clip* last = nullptr;
    std::int64_t maxId = 0;
    for (const auto& clip : track.clips) {
        maxId = std::max(maxId, clip.id.value);
        if (!isCompClipOf(set, clip.assetRef, clip.startBeat))
            continue;
        first = first != nullptr ? first : &clip;
        last = &clip;
    }
    if (first != nullptr) {
        out = *first;
        out.fadeOutBeats = last->fadeOutBeats;
        out.muted = first->muted;
    } else {
        out.id = ClipId{maxId + 1};
    }
    out.name = takeClipName(set, set.soloTake);
    out.assetRef = take.assetRef;
    out.startBeat = take.startBeat;
    out.lengthBeats = take.lengthBeats;
    out.sourceStartSeconds = take.sourceStartSeconds;
    return out;
}

juce::String clipLabelOf(const Track& track, const Clip& clip) {
    const auto* set = clip.assetRef.isEmpty() ? nullptr : soloedSetOf(track, clip);
    return set != nullptr ? takeClipName(*set, set->soloTake) + " (solo)" : clip.name;
}

std::vector<Clip> clipsAsPlayed(const Track& track) {
    std::vector<Clip> out;
    std::vector<Clip> solos;
    for (const auto& set : track.takeSets)
        if (set.soloTake >= 0)
            solos.push_back(soloClipOf(track, set));
    for (const auto& clip : track.clips)
        if (solos.empty() || soloedSetOf(track, clip) == nullptr)
            out.push_back(clip);
    if (solos.empty())
        return out;
    out.insert(out.end(), solos.begin(), solos.end());
    std::stable_sort(out.begin(), out.end(), [](const Clip& a, const Clip& b) { return a.startBeat < b.startBeat; });
    return out;
}

bool toggleSoloTake(TimelineDoc& doc, TrackId track, int setId, int take) {
    const auto* found = findSet(doc, track, setId);
    if (found == nullptr || take < 0 || take >= (int)found->takes.size())
        return false;
    auto sets = doc.getTrack(track)->takeSets;
    for (auto& s : sets)
        if (s.id == setId)
            s.soloTake = s.soloTake == take ? -1 : take;
    return doc.setTakeSets(track, std::move(sets));
}

int addTakeSet(TimelineDoc& doc, TrackId track, std::vector<Take> takes, double secondsPerBeat,
               const TempoMapData* map) {
    const auto* t = doc.getTrack(track);
    if (t == nullptr || t->kind != TrackKind::Audio || takes.size() < 2 || (int)takes.size() > TakeSet::kMaxTakes)
        return 0;
    TakeSet set;
    for (const auto& s : t->takeSets)
        set.id = std::max(set.id, s.id);
    ++set.id;
    set.takes = std::move(takes);
    set.comp = initialComp(set.takes);
    auto sets = t->takeSets;
    sets.push_back(set);
    TimelineDoc::NotificationBatch batch(doc);
    if (!doc.setTakeSets(track, std::move(sets)))
        return 0;
    rematerialise(doc, track, set, secondsPerBeat, map);
    return set.id;
}

bool swipeTakeComp(TimelineDoc& doc, TrackId track, int setId, double fromBeat, double toBeat, int take,
                   double secondsPerBeat, const TempoMapData* map) {
    const auto* found = findSet(doc, track, setId);
    if (found == nullptr)
        return false;
    TakeSet set = *found;
    set.comp = paintComp(set.comp, set.takes, fromBeat, toBeat, take);
    if (set.comp == found->comp)
        return false;
    auto sets = doc.getTrack(track)->takeSets;
    for (auto& s : sets)
        if (s.id == setId)
            s = set;
    TimelineDoc::NotificationBatch batch(doc);
    if (!doc.setTakeSets(track, std::move(sets)))
        return false;
    rematerialise(doc, track, set, secondsPerBeat, map);
    return true;
}

bool keepTakeComposite(TimelineDoc& doc, TrackId track, int setId) {
    if (findSet(doc, track, setId) == nullptr)
        return false;
    auto sets = doc.getTrack(track)->takeSets;
    sets.erase(std::remove_if(sets.begin(), sets.end(), [setId](const TakeSet& s) { return s.id == setId; }),
               sets.end());
    return doc.setTakeSets(track, std::move(sets));
}

} // namespace synth
