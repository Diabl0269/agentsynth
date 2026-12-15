// Re-targets a filter sweep a small local model aimed at a module nobody created. It writes `writeLane` on "cutoff"
// with a "nodeId" one past the last id it declared (the Filter it means is the one its track already carries, which
// the answer never names), and the lane would be skipped as "a module the answer never created". The intent is not
// ambiguous when exactly one Filter exists in the answer, or when the answer builds Oscillator / Wavetable tracks,
// each of which the build gives a bypassed default Filter. Documented in
// docs/ai/timeline-ops.md#default-stages-and-inserts.
#include "AIIntegrationServiceInternal.h"

#include "Timeline/TimelineOps.h"

#include <algorithm>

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

// The track a sweep goes to when the answer declares no Filter: the last lead-like one, else the last one.
const TrackInfo* pickDefaultFilterTrack(const Declared& declared) {
    const TrackInfo* lastOfAny = nullptr;
    const TrackInfo* lastLeadLike = nullptr;
    for (const auto& track : declared.tracks)
        if (track.buildsDefaultFilter) {
            lastOfAny = &track;
            if (containsAny(track.name, {"lead", "melody", "arp", "acid"}))
                lastLeadLike = &track;
        }
    return lastLeadLike != nullptr ? lastLeadLike : lastOfAny;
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

// Leaves the lane's id as it is and reserves it for the default Filter of the best track.
bool aimAtDefaultFilter(juce::uint32 orphanId, const Declared& declared, Plan& out) {
    const TrackInfo* track = pickDefaultFilterTrack(declared);
    if (track == nullptr)
        return false;
    const bool reserved = std::any_of(out.reservations.begin(), out.reservations.end(), [&](const Reservation& r) {
        return r.id == orphanId && r.insertIndex == Reservation::kDefaultFilter;
    });
    if (!reserved)
        out.reservations.push_back({orphanId, track->buildIndex, Reservation::kDefaultFilter});
    out.notes.push_back(movedNote("the " + track->name.substring(0, kNoteNameMaxChars) + " track's filter"));
    return true;
}

} // namespace

void repairOrphanLanes(juce::DynamicObject& root, const std::set<juce::uint32>& liveIds, Plan& out) {
    auto* ops = root.getProperty("timelineOps").getArray();
    if (ops == nullptr)
        return;
    const Declared declared = readDeclared(root);
    for (const auto& opVar : *ops) {
        auto* lane = opVar.getDynamicObject();
        juce::uint32 id = 0;
        if (lane == nullptr || !isFilterSweepById(opVar) || !readPlanId(lane->getProperty("nodeId"), id) ||
            declared.ids.count(id) > 0 || liveIds.count(id) > 0)
            continue;
        // No target leaves the lane as it was: readPlan then skips it with its own note.
        if (!aimAtDeclaredFilter(*lane, id, declared, out) && declared.filters.empty())
            aimAtDefaultFilter(id, declared, out);
    }
}

} // namespace synth::projectedit
