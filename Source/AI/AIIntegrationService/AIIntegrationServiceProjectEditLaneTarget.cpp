// Re-targets a filter sweep a small local model aimed at a module nobody created. It writes `writeLane` on "cutoff"
// with a "nodeId" one past the last id it declared (the Filter it means is the one its track already carries, which
// the answer never names), and the lane would be skipped as "a module the answer never created". The intent is not
// ambiguous when exactly one Filter exists in the answer, or when the answer builds Oscillator / Wavetable tracks,
// each of which the build gives a bypassed default Filter; of those, the track that plays the most beats under the
// sweep takes it. In a local model's song such a sweep is also opened up to a range that is heard (widenSweep).
// Documented in docs/ai/timeline-ops.md#default-stages-and-inserts.
#include "AIIntegrationServiceInternal.h"
#include "Transport/BarSpan.h"

#include "Timeline/AutomationKernel.h"
#include "Timeline/TimelineOps.h"

#include <algorithm>
#include <cmath>
#include <limits>
#include <optional>
#include <set>

namespace synth::projectedit {

namespace {

// How much of a track's name a chat card line carries.
constexpr int kNoteNameMaxChars = 40;

// A writeLane that names a module by "nodeId" alone and sweeps a Filter setting.
bool isFilterSweepById(const juce::var& op) {
    const juce::String param = op.getProperty("paramId", {}).toString();
    return op.getProperty("op", {}).toString() == "writeLane" && op.hasProperty("nodeId") &&
           !op.hasProperty("nodeUuid") && (param == "cutoff" || param == "resonance");
}

struct TrackInfo {
    juce::DynamicObject* op = nullptr;
    int buildIndex = 0; // among the addInstrumentTrack ops, the order the build reports them in
    juce::String name;
    bool hasFilterInsert = false;
    bool buildsDefaultFilter = false; // an Oscillator or Wavetable built without a Filter insert
};

// Everything the answer declares that a sweep could name or land on.
struct Declared {
    std::set<juce::uint32> ids;                 // every id the answer introduces
    std::vector<juce::DynamicObject*> filters;  // each Filter insert or patch node
    std::vector<const TrackInfo*> filterTracks; // the track of each entry of `filters` (null for a patch node)
    std::vector<TrackInfo> tracks;
};

void noteId(const juce::var& idVar, std::set<juce::uint32>& ids) {
    if (juce::uint32 id = 0; readPlanId(idVar, id))
        ids.insert(id);
}

void readTrack(juce::DynamicObject& op, int buildIndex, Declared& declared) {
    TrackInfo track;
    track.op = &op;
    track.buildIndex = buildIndex;
    track.name = op.getProperty("name").toString();
    noteId(op.getProperty("instrumentId"), declared.ids);
    noteId(op.getProperty("envelope").getProperty("id", {}), declared.ids);
    if (const auto* inserts = op.getProperty("inserts").getArray())
        for (const auto& insert : *inserts) {
            noteId(insert.getProperty("id", {}), declared.ids);
            track.hasFilterInsert = track.hasFilterInsert || insert.getProperty("type", {}).toString() == "Filter";
        }
    const juce::String instrument = op.getProperty("instrument").toString();
    // A core sound the app may build as a Sampler has no default Filter, so it is never counted on.
    track.buildsDefaultFilter = TimelineOps::instrumentSupportsPolyTrack(instrument) && !track.hasFilterInsert &&
                                op.getProperty("sound").toString().isEmpty();
    declared.tracks.push_back(track);
}

Declared readDeclared(juce::DynamicObject& root) {
    Declared declared;
    int buildIndex = 0;
    if (auto* ops = root.getProperty("timelineOps").getArray())
        for (const auto& opVar : *ops)
            if (auto* op = opVar.getDynamicObject();
                op != nullptr && op->getProperty("op").toString() == "addInstrumentTrack")
                readTrack(*op, buildIndex++, declared);
    for (const auto& track : declared.tracks)
        if (const auto* inserts = track.op->getProperty("inserts").getArray())
            for (const auto& insert : *inserts)
                if (insert.getProperty("type", {}).toString() == "Filter") {
                    declared.filters.push_back(insert.getDynamicObject());
                    declared.filterTracks.push_back(&track);
                }
    if (const auto* nodes = root.getProperty("nodes").getArray())
        for (const auto& node : *nodes) {
            noteId(node.getProperty("id", {}), declared.ids);
            if (node.getProperty("type", {}).toString() == "Filter") {
                declared.filters.push_back(node.getDynamicObject());
                declared.filterTracks.push_back(nullptr);
            }
        }
    return declared;
}

bool containsAny(const juce::String& name, std::initializer_list<const char*> words) {
    return std::any_of(words.begin(), words.end(), [&](const char* word) { return name.containsIgnoreCase(word); });
}

// First and last beat a lane's points are written on; false when it has none.
bool laneSpan(const juce::DynamicObject& lane, double& first, double& last) {
    const auto* points = lane.getProperty("points").getArray();
    if (points == nullptr || points->isEmpty())
        return false;
    first = std::numeric_limits<double>::max();
    last = std::numeric_limits<double>::lowest();
    for (const auto& point : *points) {
        const double beat = static_cast<double>(point.getProperty("beat", 0.0));
        first = std::min(first, beat);
        last = std::max(last, beat);
    }
    return true;
}

// Whole beats of [first, last] that a note of the clip sounds in, added to `cells`.
void addClipBeats(const juce::var& clip, double first, double last, std::set<int>& cells) {
    const double clipStart = static_cast<double>(clip.getProperty("startBeat", 0.0));
    const double clipEnd = clipStart + static_cast<double>(clip.getProperty("lengthBeats", 0.0));
    const auto* notes = clip.getProperty("notes", {}).getArray();
    if (notes == nullptr)
        return;
    for (const auto& note : *notes) {
        const double from = clipStart + static_cast<double>(note.getProperty("startBeat", 0.0));
        const double to =
            std::min(clipEnd, from + std::max(0.0, static_cast<double>(note.getProperty("lengthBeats", 0.0))));
        const int firstCell = static_cast<int>(std::floor(std::max(from, first)));
        const int endCell = static_cast<int>(std::ceil(std::min(to, last)));
        for (int cell = firstCell; cell < endCell; ++cell)
            cells.insert(cell);
    }
}

// How many whole beats of [first, last] the notes the answer places on `trackName` sound in.
int beatsPlayedInSpan(const juce::Array<juce::var>& ops, const juce::String& trackName, double first, double last) {
    std::set<int> cells;
    for (const auto& op : ops)
        if (op.getProperty("op", {}).toString() == "placeClips" && op.getProperty("track", {}).isString() &&
            op.getProperty("track", {}).toString() == trackName)
            if (const auto* clips = op.getProperty("clips", {}).getArray())
                for (const auto& clip : *clips)
                    addClipBeats(clip, first, last, cells);
    return static_cast<int>(cells.size());
}

// The first beat a note of `trackName` sounds on, and the last beat any placed clip reaches.
bool placedSpan(const juce::Array<juce::var>& ops, const juce::String& trackName, double& firstNote, double& songEnd) {
    bool found = false;
    firstNote = std::numeric_limits<double>::max();
    songEnd = 0.0;
    for (const auto& op : ops) {
        if (op.getProperty("op", {}).toString() != "placeClips")
            continue;
        const bool own = op.getProperty("track", {}).isString() && op.getProperty("track", {}).toString() == trackName;
        if (const auto* clips = op.getProperty("clips", {}).getArray())
            for (const auto& clip : *clips) {
                const double start = static_cast<double>(clip.getProperty("startBeat", 0.0));
                songEnd = std::max(songEnd, start + static_cast<double>(clip.getProperty("lengthBeats", 0.0)));
                if (const auto* notes = clip.getProperty("notes", {}).getArray(); own && notes != nullptr)
                    for (const auto& note : *notes) {
                        firstNote =
                            std::min(firstNote, start + static_cast<double>(note.getProperty("startBeat", 0.0)));
                        found = true;
                    }
            }
    }
    return found;
}

// A sweep over a stretch where its track is silent moves, whole, to start where the track's first note sounds (the
// same length and shape, kept inside the song). Returns that start beat when it moved.
std::optional<double> shiftToTrackEntry(juce::DynamicObject& lane, const juce::Array<juce::var>& ops,
                                        const juce::String& trackName) {
    double first = 0.0, last = 0.0, entry = 0.0, songEnd = 0.0;
    if (!laneSpan(lane, first, last) || !placedSpan(ops, trackName, entry, songEnd) ||
        beatsPlayedInSpan(ops, trackName, first, last) > 0)
        return std::nullopt;
    const double shift = std::min(entry, songEnd - (last - first)) - first;
    if (shift <= 0.0)
        return std::nullopt;
    for (const auto& point : *lane.getProperty("points").getArray())
        point.getDynamicObject()->setProperty("beat", static_cast<double>(point.getProperty("beat", 0.0)) + shift);
    return first + shift;
}

// The track a sweep goes to when the answer declares no Filter: of the tracks that build a default Filter, the one
// whose notes sound the most beats under the lane; a tie goes to a lead-like name, then the last. When none plays
// under the lane (or it has no points): the last lead-like one, else the last one.
const TrackInfo* pickDefaultFilterTrack(const Declared& declared, const juce::Array<juce::var>& ops,
                                        const juce::DynamicObject& lane) {
    double first = 0.0, last = 0.0;
    const bool hasSpan = laneSpan(lane, first, last);
    const TrackInfo* best = nullptr;
    int bestBeats = 0;
    bool bestLeadLike = false;
    for (const auto& track : declared.tracks) {
        if (!track.buildsDefaultFilter)
            continue;
        const bool leadLike = containsAny(track.name, {"lead", "melody", "arp", "acid"});
        const int beats = hasSpan ? beatsPlayedInSpan(ops, track.name, first, last) : 0;
        const bool better = best == nullptr || beats > bestBeats || (beats == bestBeats && (leadLike || !bestLeadLike));
        if (better) {
            best = &track;
            bestBeats = beats;
            bestLeadLike = leadLike;
        }
    }
    return best;
}

// The range a sweep is opened up to, relative to the part it filters: closed at the pitch of its middle note (lower,
// the low-pass takes the note itself away and the sweep is a fade-in), open 3 octaves of overtones above that, at least
// 6 kHz. Not one fixed range: a 300 Hz to 6 kHz left a lead near 1 kHz silent, then flat.
constexpr double kClosedHzMin = 200.0;
constexpr double kClosedHzMax = 1500.0;
constexpr double kOpenHzMin = 6000.0;
constexpr double kOpenOverClosed = 8.0;
constexpr int kSemitonesPerOctave = 12;

// The pitch, in Hz, of the middle note the answer places on `track`, its instrument's octave counted; none without
// notes.
std::optional<double> middleNoteHz(const TrackInfo& track, const juce::Array<juce::var>& ops) {
    std::vector<int> pitches;
    for (const auto& op : ops)
        if (op.getProperty("op", {}).toString() == "placeClips" && op.getProperty("track", {}).isString() &&
            op.getProperty("track", {}).toString() == track.name)
            if (const auto* clips = op.getProperty("clips", {}).getArray())
                for (const auto& clip : *clips)
                    if (const auto* notes = clip.getProperty("notes", {}).getArray())
                        for (const auto& note : *notes)
                            pitches.push_back(static_cast<int>(note.getProperty("pitch", 0)));
    if (pitches.empty())
        return std::nullopt;
    const auto middle = pitches.begin() + static_cast<std::ptrdiff_t>(pitches.size() / 2);
    std::nth_element(pitches.begin(), middle, pitches.end());
    const int octave = static_cast<int>(track.op->getProperty("instrumentParams").getProperty("octave", 0));
    return juce::MidiMessage::getMidiNoteInHertz(*middle + kSemitonesPerOctave * octave);
}

// The tension that takes a straight segment from `from` to `to` through their geometric middle, so a sweep opens by
// even musical steps instead of jumping most of the way in its first bar (AutomationKernel: gamma = 2^(2 * tension)).
double evenPitchTension(double from, double to) {
    const double root = std::sqrt(from * to);
    const double gamma = std::log2((to - from) / (root - from));
    return juce::jlimit(-static_cast<double>(kMaxLaneTension), static_cast<double>(kMaxLaneTension),
                        std::log2(gamma) / 2.0);
}

// Opens a cutoff sweep a small model wrote too narrow, or below the notes it filters, up to a range that is heard. The
// direction, the beats and the shape (each point's place between the lowest and highest, by pitch) stay; a lane that
// already reaches as far, holds one value or has no notes to go by is left alone. True when it changed.
bool widenSweep(juce::DynamicObject& lane, const TrackInfo& track, const juce::Array<juce::var>& ops) {
    auto* points = lane.getProperty("points").getArray();
    const auto noteHz = middleNoteHz(track, ops);
    if (lane.getProperty("paramId").toString() != "cutoff" || points == nullptr || !noteHz.has_value())
        return false;
    double lowest = std::numeric_limits<double>::max(), highest = 0.0;
    for (const auto& point : *points) {
        const double value = static_cast<double>(point.getProperty("value", 0.0));
        lowest = std::min(lowest, value);
        highest = std::max(highest, value);
    }
    const double closed = std::round(juce::jlimit(kClosedHzMin, kClosedHzMax, *noteHz));
    const double open = std::max({highest, kOpenHzMin, closed * kOpenOverClosed});
    if (lowest <= 0.0 || highest <= lowest || (juce::approximatelyEqual(lowest, closed) && highest >= open))
        return false;
    for (const auto& point : *points) {
        const double value = static_cast<double>(point.getProperty("value", 0.0));
        const double place = std::log(value / lowest) / std::log(highest / lowest);
        point.getDynamicObject()->setProperty("value", std::round(closed * std::pow(open / closed, place)));
    }
    for (int i = 0; i + 1 < points->size(); ++i) {
        auto* point = points->getReference(i).getDynamicObject();
        const double from = static_cast<double>(point->getProperty("value"));
        const double to = static_cast<double>(points->getReference(i + 1).getProperty("value", 0.0));
        const int curve = point->hasProperty("curve") ? static_cast<int>(point->getProperty("curve"))
                                                      : static_cast<int>(BreakpointCurve::Linear);
        if (curve == static_cast<int>(BreakpointCurve::Linear) && !point->hasProperty("tension") &&
            std::abs(std::log2(to / from)) > 0.01)
            point->setProperty("tension", evenPitchTension(from, to));
    }
    return true;
}

PlanNote movedNote(const juce::String& where) {
    return {PlanNote::Kind::Repaired, {}, "the filter sweep was put on " + where};
}

// Points the lane at the one Filter the answer declares. An insert with no id of its own takes the lane's.
bool aimAtDeclaredFilter(juce::DynamicObject& lane, juce::uint32 orphanId, const Declared& declared, Plan& out) {
    if (declared.filters.size() != 1)
        return false;
    juce::DynamicObject& filter = *declared.filters.front();
    juce::uint32 target = orphanId;
    if (filter.hasProperty("id") && !readPlanId(filter.getProperty("id"), target))
        return false;
    filter.setProperty("id", juce::var(static_cast<juce::int64>(target)));
    lane.setProperty("nodeId", juce::var(static_cast<juce::int64>(target)));
    const TrackInfo* track = declared.filterTracks.front();
    out.notes.push_back(movedNote(track != nullptr
                                      ? "the " + track->name.substring(0, kNoteNameMaxChars) + " track's filter"
                                      : juce::String("the filter the answer made")));
    return true;
}

// Leaves the lane's id as it is and reserves it for the default Filter of the track that plays under the sweep.
bool aimAtDefaultFilter(juce::DynamicObject& lane, juce::uint32 orphanId, const Declared& declared,
                        const juce::Array<juce::var>& ops, bool localSong, Plan& out) {
    const TrackInfo* track = pickDefaultFilterTrack(declared, ops, lane);
    if (track == nullptr)
        return false;
    const bool reserved = std::any_of(out.reservations.begin(), out.reservations.end(), [&](const Reservation& r) {
        return r.id == orphanId && r.insertIndex == Reservation::kDefaultFilter;
    });
    if (!reserved)
        out.reservations.push_back({orphanId, track->buildIndex, Reservation::kDefaultFilter});
    juce::String note =
        "the filter sweep was put on the " + track->name.substring(0, kNoteNameMaxChars) + " track's filter";
    if (const auto entry = shiftToTrackEntry(lane, ops, track->name); entry.has_value())
        note += ", starting where the " + track->name.substring(0, kNoteNameMaxChars) + " comes in (bar " +
                juce::String(bars::numberAt(out.meter, *entry)) + ")";
    // This Filter is one the answer never described, a plain low-pass, so the values written fit no filter it knew of.
    if (localSong && widenSweep(lane, *track, ops))
        note += ", made wider so it is clearly heard";
    out.notes.push_back({PlanNote::Kind::Repaired, {}, note});
    return true;
}

} // namespace

void repairOrphanLanes(juce::DynamicObject& root, const std::set<juce::uint32>& liveIds, bool localSong, Plan& out) {
    auto* ops = root.getProperty("timelineOps").getArray();
    if (ops == nullptr)
        return;
    const Declared declared = readDeclared(root);
    for (int i = 0; i < ops->size(); ++i) {
        const auto& opVar = ops->getReference(i);
        auto* lane = opVar.getDynamicObject();
        const size_t noted = out.notes.size();
        juce::uint32 id = 0;
        if (lane == nullptr || !isFilterSweepById(opVar) || !readPlanId(lane->getProperty("nodeId"), id) ||
            declared.ids.count(id) > 0 || liveIds.count(id) > 0)
            continue;
        // No target leaves the lane as it was: readPlan then skips it with its own note.
        if (!aimAtDeclaredFilter(*lane, id, declared, out) && declared.filters.empty())
            aimAtDefaultFilter(*lane, id, declared, *ops, localSong, out);
        if (out.notes.size() > noted)
            out.notes.back().op = i;
    }
}

} // namespace synth::projectedit
