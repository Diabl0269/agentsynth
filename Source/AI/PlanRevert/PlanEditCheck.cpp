#include "PlanEditCheck.h"
#include "AI/PartNames.h"
#include <algorithm>
#include <functional>
#include <map>
#include <set>

namespace synth::planedits {

// Concern: a whitelist diff. Only the fields listed here can make a change, so a new display field a module or a track
// saves can never raise a false "you changed this".

namespace {

using planrevert::PlanSnapshot;
using planrevert::sameVar;

const juce::Array<juce::var>& list(const juce::var& object, const char* key) {
    static const juce::Array<juce::var> none;
    const auto* array = object.getProperty(key, {}).getArray();
    return array != nullptr ? *array : none;
}

juce::String text(const juce::var& object, const char* key) { return object.getProperty(key, {}).toString(); }
juce::int64 number(const juce::var& object, const char* key) { return (juce::int64)object.getProperty(key, -1); }

// The graph of one snapshot, by node uuid. The hidden node a modulation amount lives in is no module of its own: the
// "modulations" list already says what it does.
struct Graph {
    explicit Graph(const PlanSnapshot& snapshot)
        : graph(snapshot.graph) {
        std::vector<std::pair<juce::String, juce::String>> all;
        std::set<juce::String> wanted;
        for (const auto& node : list(graph, "nodes")) {
            const auto uuid = text(node, "uuid");
            uuidOf[number(node, "id")] = uuid;
            if (text(node, "type") == "Attenuverter") {
                hidden.insert(uuid);
                continue;
            }
            nodes[uuid] = node;
            const auto shown = text(node, "displayName");
            all.emplace_back(uuid, shown.isNotEmpty() ? shown : text(node, "type"));
            wanted.insert(uuid);
        }
        names = partnames::numbered(all, wanted);
        for (const auto& [uuid, name] : all)
            names.emplace(uuid, name); // the only one of its kind keeps its plain name
    }

    juce::String uuid(juce::int64 id) const {
        const auto found = uuidOf.find(id);
        return found != uuidOf.end() ? found->second : juce::String();
    }
    bool holds(const juce::String& id) const { return nodes.count(id) > 0; }

    juce::var graph;
    std::map<juce::int64, juce::String> uuidOf;
    std::map<juce::String, juce::var> nodes;
    std::map<juce::String, juce::String> names;
    std::set<juce::String> hidden;
};

// What an automation lane drives. The engine writes a lane's value straight over the live one while it plays, and the
// value before is kept nowhere, so such a setting says nothing about what the user did.
struct Driven {
    void add(const PlanSnapshot& snapshot, const Graph& graph) {
        for (const auto& track : list(snapshot.timeline, "tracks"))
            for (const auto& lane : list(track, "lanes")) {
                if ((int)lane.getProperty("recordMode", 1) == 0) // Off: the lane does not play
                    continue;
                const auto uuid = text(lane, "nodeUuid");
                settings.insert(uuid + "/" + text(lane, "paramId"));
                nodes.insert(uuid);
                modulationAmount = modulationAmount || graph.hidden.count(uuid) > 0;
            }
    }
    bool holds(const juce::String& uuid, const juce::String& param) const {
        return settings.count(uuid + "/" + param) > 0;
    }

    std::set<juce::String> settings, nodes;
    bool modulationAmount = false; // some modulation's amount is automated: which one is not worth telling apart
};

bool sameSettings(const juce::var& a, const juce::var& b, const juce::String& uuid, const Driven& driven) {
    std::set<juce::String> keys;
    for (const auto* params : {&a, &b})
        if (const auto* object = params->getDynamicObject())
            for (const auto& entry : object->getProperties())
                keys.insert(entry.name.toString());
    return std::all_of(keys.begin(), keys.end(), [&](const auto& key) {
        return driven.holds(uuid, key) || sameVar(a.getProperty(key, {}), b.getProperty(key, {}));
    });
}

bool sameModule(const juce::var& a, const juce::var& b, const juce::String& uuid, const Driven& driven) {
    if (text(a, "type") != text(b, "type") ||
        !sameSettings(a.getProperty("params", {}), b.getProperty("params", {}), uuid, driven))
        return false;
    // A hosted plugin keeps its settings in its state blob, so a lane on it makes the whole blob move.
    return driven.nodes.count(uuid) > 0 || sameVar(a.getProperty("state", {}), b.getProperty("state", {}));
}

// Every cable (or modulation) of a graph whose ends are both modules, as "who, where" -> what it carries.
struct Wire {
    juce::String from, to;
    juce::var carries;
};
std::map<juce::String, Wire> wires(const Graph& graph, bool modulation, const Driven& driven) {
    std::map<juce::String, Wire> all;
    for (const auto& entry : list(graph.graph, modulation ? "modulations" : "connections")) {
        const auto from = graph.uuid(number(entry, modulation ? "source" : "src"));
        const auto to = graph.uuid(number(entry, modulation ? "dest" : "dst"));
        if (!graph.holds(from) || !graph.holds(to))
            continue;
        const auto key = from + ":" + text(entry, modulation ? "sourcePort" : "srcPort") + ">" + to + ":" +
                         text(entry, modulation ? "destPort" : "dstPort") +
                         (!modulation && (bool)entry.getProperty("isMidi", false) ? "m" : "");
        juce::Array<juce::var> carries;
        if (modulation) {
            carries.add(entry.getProperty("bypass", {}));
            carries.add(entry.getProperty("curve", {}));
            if (!driven.modulationAmount)
                carries.add(entry.getProperty("amount", {}));
        }
        all[key] = {from, to, juce::var(carries)};
    }
    return all;
}

// What a plan names. Ids are read against the project the request saw: that is what the model was shown.
struct Wanted {
    std::set<juce::String> modules; // by uuid
    std::set<juce::String> wired;   // modules whose cables the plan touches
    std::set<juce::int64> ids;      // every module id the plan uses, known or new
    std::set<juce::int64> tracks;   // by track id
    std::set<juce::int64> shifted;  // tracks named by an index that means another track by now
    std::set<juce::String> newTracks, sections;
    std::set<juce::String> lanes; // "uuid/param"
    std::vector<std::pair<double, double>> newSections;
    bool liveIndexes = false; // the indexes are the placement's, counted in the project as it is now
    bool allTracks = false, tempo = false, songKey = false, placesSections = false;
};

const juce::var* trackById(const PlanSnapshot& snapshot, juce::int64 id) {
    for (const auto& track : list(snapshot.timeline, "tracks"))
        if (number(track, "id") == id)
            return &track;
    return nullptr;
}

// A placed plan counts its indexes with the copies already in, each right below its source: the index without them.
int indexBeforeCopies(int index, const planplace::Placement* placed) {
    if (placed == nullptr)
        return index;
    for (int before = 0; before <= index; ++before) {
        const auto copies = std::count_if(placed->copies.begin(), placed->copies.end(),
                                          [before](const auto& copy) { return copy.source < before; });
        if (before + (int)copies == index)
            return before;
    }
    return index;
}

void wantTrack(const juce::var& selector, const PlanSnapshot& seen, const PlanSnapshot& now,
               const planplace::Placement* placed, Wanted& wanted) {
    const auto& tracks = list(seen.timeline, "tracks");
    if (selector.isObject()) {
        const auto index = indexBeforeCopies((int)number(selector, "index"), placed);
        const auto& live = list(now.timeline, "tracks");
        const juce::int64 is = juce::isPositiveAndBelow(index, live.size()) ? number(live[index], "id") : -1;
        if (wanted.liveIndexes) { // written by the placement for two tracks of one name, not by the model
            wanted.tracks.insert(is);
            return;
        }
        const juce::int64 was = juce::isPositiveAndBelow(index, tracks.size()) ? number(tracks[index], "id") : -1;
        for (const auto id : {was, is})
            if (id >= 0)
                wanted.tracks.insert(id);
        if (was >= 0 && was != is)
            wanted.shifted.insert(was);
        return;
    }
    if (wanted.newTracks.count(selector.toString()) > 0)
        return; // a track the plan makes, whatever once had that name
    for (const auto& track : tracks)
        if (text(track, "name") == selector.toString())
            wanted.tracks.insert(number(track, "id"));
}

void readOps(const juce::var& plan, const PlanSnapshot& seen, const PlanSnapshot& now, const Graph& graph,
             const planplace::Placement* placed, Wanted& wanted) {
    if (placed != nullptr)
        for (const auto& copy : placed->copies)
            wanted.newTracks.insert(copy.name);
    for (const auto& op : list(plan, "timelineOps")) {
        const auto name = text(op, "op");
        if (name == "writeLane") {
            const auto uuid = op.hasProperty("nodeUuid") ? text(op, "nodeUuid") : graph.uuid(number(op, "nodeId"));
            wanted.modules.insert(uuid);
            wanted.lanes.insert(uuid + "/" + text(op, "paramId"));
        } else if (name == "setTempo") {
            wanted.tempo = true;
        } else if (name == "setSongKey") {
            wanted.songKey = true;
        } else if (name == "makeSection") {
            wanted.sections.insert(text(op, "name"));
            wanted.newSections.emplace_back((double)op.getProperty("startBeat", 0.0),
                                            (double)op.getProperty("endBeat", 0.0));
        } else if (name == "placeSection") {
            wanted.sections.insert(text(op, "name"));
            wanted.placesSections = true;
        } else if (name == "addTrack" || name == "addInstrumentTrack") {
            wanted.newTracks.insert(text(op, "name"));
        } else if (name == "clearRange") {
            const auto& named = list(op, "tracks");
            wanted.allTracks = wanted.allTracks || named.isEmpty();
            for (const auto& track : named)
                wantTrack(track, seen, now, placed, wanted);
        } else if (op.hasProperty("track")) {
            wantTrack(op.getProperty("track", {}), seen, now, placed, wanted);
        }
    }
}

// The modules come from the model's own patch; the timeline steps from the plan as placed.
Wanted wantedBy(const juce::var& plan, const PlanSnapshot& seen, const PlanSnapshot& now, const Graph& graph,
                const planplace::Placement* placed) {
    Wanted wanted;
    const auto want = [&](juce::int64 id, bool wired) {
        wanted.ids.insert(id);
        if (const auto uuid = graph.uuid(id); uuid.isNotEmpty()) {
            wanted.modules.insert(uuid);
            if (wired)
                wanted.wired.insert(uuid);
        }
    };
    for (const auto& node : list(plan, "nodes"))
        want(number(node, "id"), false);
    for (const auto& id : list(plan, "remove"))
        want((juce::int64)id, true);
    for (const auto& id : list(plan.getProperty("module", {}), "members"))
        want((juce::int64)id, false);
    for (const auto& cable : list(plan, "connections"))
        for (const char* end : {"src", "dst"})
            want(number(cable, end), true);
    for (const char* key : {"modulations", "removeModulations"})
        for (const auto& modulation : list(plan, key))
            for (const char* end : {"source", "dest"})
                want(number(modulation, end), true);
    const auto& ops = list(plan, "timelineOps");
    wanted.liveIndexes = placed != nullptr && std::none_of(ops.begin(), ops.end(), [](const auto& op) {
                             return op.getProperty("track", {}).isObject();
                         });
    readOps(placed != nullptr ? placed->plan : plan, seen, now, graph, placed, wanted);
    // A track the plan writes to needs its instrument to be heard.
    for (const auto id : wanted.tracks)
        if (const auto* track = trackById(seen, id))
            if (const auto uuid = text(*track, "bindingUuid"); graph.holds(uuid))
                wanted.wired.insert("instrument:" + uuid);
    return wanted;
}

// A plan of timeline steps alone runs no patch, so whatever mode it carries it wipes nothing.
bool holdsPatch(const juce::var& plan) {
    const auto keys = {"nodes", "connections", "remove", "modulations", "removeModulations"};
    return std::any_of(keys.begin(), keys.end(), [&plan](const char* key) { return plan.hasProperty(key); });
}

class Diff {
public:
    // `wanted` null: everything counts.
    Diff(const PlanSnapshot& seenState, const PlanSnapshot& nowState, const juce::var* plan, bool merge,
         const planplace::Placement* placed)
        : seen(seenState)
        , now(nowState)
        , before(seen)
        , after(now)
        , everyModule(plan == nullptr || (!merge && holdsPatch(*plan)))
        , everything(plan == nullptr) {
        driven.add(seen, before);
        driven.add(now, after);
        if (plan != nullptr)
            wanted = wantedBy(*plan, seen, now, before, placed);
        modules();
        cables(false);
        cables(true);
        tracks();
        lanes();
        sections();
        if ((everything || wanted.tempo) && std::abs(seen.tempo - now.tempo) > 1e-9)
            note("tempo", "the tempo", Edit::How::changed);
        if ((everything || wanted.songKey) && !sameVar(seen.songKey, now.songKey))
            note("key", "the song key", Edit::How::changed);
    }

    std::vector<Edit> edits() const {
        std::vector<Edit> result;
        for (const auto& key : order)
            result.push_back(found.at(key));
        std::stable_partition(result.begin(), result.end(),
                              [](const auto& edit) { return edit.how == Edit::How::deleted; });
        return result;
    }

private:
    // One thing is named once, however much of it changed; that it is gone says more than that it changed.
    void note(const juce::String& key, const juce::String& name, Edit::How how, bool lost = false) {
        const auto [at, isNew] = found.emplace(key, Edit{name, how, lost});
        if (isNew)
            order.push_back(key);
        else if (how == Edit::How::deleted)
            at->second = {name, how, lost};
    }

    void modules() {
        for (const auto& [uuid, node] : before.nodes) {
            const auto other = after.nodes.find(uuid);
            const bool gone = other == after.nodes.end();
            const bool counts =
                everyModule || wanted.modules.count(uuid) > 0 || (gone && wanted.wired.count("instrument:" + uuid) > 0);
            if (counts && (gone || !sameModule(node, other->second, uuid, driven)))
                note(uuid, before.names.at(uuid), gone ? Edit::How::deleted : Edit::How::changed,
                     gone && !everyModule && wanted.modules.count(uuid) > 0);
        }
        // A module the user added can take the id the plan picked for a new one of its own.
        for (const auto& [uuid, node] : after.nodes)
            if (!before.holds(uuid) && (everyModule || wanted.ids.count(number(node, "id")) > 0))
                note(uuid, after.names.at(uuid), Edit::How::added);
    }

    void cables(bool modulation) {
        const auto was = wires(before, modulation, driven), is = wires(after, modulation, driven);
        const auto compare = [&](const auto& these, const auto& others) {
            for (const auto& [key, wire] : these) {
                // A cable that went with its module is that module's own change.
                if (!before.holds(wire.from) || !before.holds(wire.to) || !after.holds(wire.from) ||
                    !after.holds(wire.to))
                    continue;
                const auto other = others.find(key);
                if (other != others.end() && sameVar(wire.carries, other->second.carries))
                    continue;
                for (const auto& end : {wire.to, wire.from})
                    if (everyModule || wanted.wired.count(end) > 0) {
                        note(end, after.names.at(end), Edit::How::changed);
                        break;
                    }
            }
        };
        compare(was, is);
        compare(is, was);
    }

    void tracks() {
        const auto& were = list(seen.timeline, "tracks");
        const auto& are = list(now.timeline, "tracks");
        for (int i = 0; i < were.size(); ++i) {
            const auto id = number(were[i], "id");
            if (!everything && !wanted.allTracks && wanted.tracks.count(id) == 0)
                continue;
            const auto* track = trackById(now, id);
            bool same = track != nullptr && wanted.shifted.count(id) == 0;
            for (const char* key : {"kind", "name", "bindingUuid", "clips"})
                same = same && sameVar(were[i].getProperty(key, {}), track->getProperty(key, {}));
            if (!same)
                note("track" + juce::String(id), text(were[i], "name"),
                     track == nullptr ? Edit::How::deleted : Edit::How::changed);
        }
        for (const auto& track : are)
            if (trackById(seen, number(track, "id")) == nullptr &&
                (everything || wanted.newTracks.count(text(track, "name")) > 0))
                note("track" + juce::String(number(track, "id")), text(track, "name"), Edit::How::added);
    }

    static std::map<juce::String, juce::var> lanePoints(const PlanSnapshot& snapshot) {
        std::map<juce::String, juce::var> all;
        for (const auto& track : list(snapshot.timeline, "tracks"))
            for (const auto& lane : list(track, "lanes"))
                all[text(lane, "nodeUuid") + "/" + text(lane, "paramId")] = lane.getProperty("points", {});
        return all;
    }

    void lanes() {
        const auto was = lanePoints(seen), is = lanePoints(now);
        std::set<juce::String> keys;
        for (const auto* side : {&was, &is})
            for (const auto& entry : *side)
                keys.insert(entry.first);
        for (const auto& key : keys) {
            if (!everything && wanted.lanes.count(key) == 0)
                continue;
            const auto a = was.find(key), b = is.find(key);
            if (a != was.end() && b != is.end() && sameVar(a->second, b->second))
                continue;
            const auto uuid = key.upToFirstOccurrenceOf("/", false, false);
            if (before.holds(uuid) && after.holds(uuid))
                note(uuid, after.names.at(uuid), Edit::How::changed);
        }
    }

    bool sectionCounts(const juce::var& section) const {
        if (everything || wanted.placesSections || wanted.sections.count(text(section, "name")) > 0)
            return true;
        const double length = section.getProperty("lengthBeats", 0.0);
        for (const auto& placement : list(section, "placements"))
            for (const auto& [start, end] : wanted.newSections)
                if (const double at = placement.getProperty("startBeat", 0.0); at < end && at + length > start)
                    return true;
        return false;
    }

    void sections() {
        const auto byId = [](const PlanSnapshot& snapshot) {
            std::map<juce::int64, juce::var> all;
            for (const auto& section : list(snapshot.timeline, "sections"))
                all[number(section, "id")] = section;
            return all;
        };
        const auto was = byId(seen), is = byId(now);
        for (const auto& [id, section] : was) {
            const auto other = is.find(id);
            const bool gone = other == is.end();
            const bool same =
                !gone && text(section, "name") == text(other->second, "name") &&
                sameVar(section.getProperty("lengthBeats", {}), other->second.getProperty("lengthBeats", {})) &&
                sameVar(section.getProperty("placements", {}), other->second.getProperty("placements", {}));
            if (!same && (sectionCounts(section) || (!gone && sectionCounts(other->second))))
                note("section" + juce::String(id), text(section, "name"),
                     gone ? Edit::How::deleted : Edit::How::changed);
        }
        for (const auto& [id, section] : is)
            if (was.count(id) == 0 && sectionCounts(section))
                note("section" + juce::String(id), text(section, "name"), Edit::How::added);
    }

    const PlanSnapshot& seen;
    const PlanSnapshot& now;
    const Graph before, after;
    const bool everyModule, everything;
    Driven driven;
    Wanted wanted;
    std::map<juce::String, Edit> found;
    std::vector<juce::String> order;
};

} // namespace

std::vector<Edit> editsBetween(const PlanSnapshot& seen, const PlanSnapshot& now) {
    return Diff(seen, now, nullptr, true, nullptr).edits();
}

std::vector<Edit> editsThatMatter(const PlanSnapshot& seen, const PlanSnapshot& now, const juce::var& plan, bool merge,
                                  const planplace::Placement* placed) {
    return Diff(seen, now, &plan, merge, placed).edits();
}

juce::String nameList(const std::vector<Edit>& edits) {
    if (edits.empty())
        return {};
    return edits.front().name +
           (edits.size() == 1 ? juce::String() : " and " + juce::String((int)edits.size() - 1) + " more");
}

bool onlyDeleted(const std::vector<Edit>& edits) {
    return !edits.empty() &&
           std::all_of(edits.begin(), edits.end(), [](const auto& edit) { return edit.how == Edit::How::deleted; });
}

} // namespace synth::planedits
