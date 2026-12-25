#include "PlanRevert.h"

#include <cmath>
#include <map>
#include <set>

namespace synth::planrevert {

// Concern: the generic three-way revert and the state check; see PlanRevert.h.

bool sameVar(const juce::var& a, const juce::var& b) {
    if (a.isArray() || b.isArray()) {
        auto* aa = a.getArray();
        auto* ba = b.getArray();
        if (aa == nullptr || ba == nullptr || aa->size() != ba->size())
            return false;
        for (int i = 0; i < aa->size(); ++i)
            if (!sameVar((*aa)[i], (*ba)[i]))
                return false;
        return true;
    }
    if (a.isObject() || b.isObject()) {
        auto* ao = a.getDynamicObject();
        auto* bo = b.getDynamicObject();
        if (ao == nullptr || bo == nullptr)
            return false;
        const auto& ap = ao->getProperties();
        const auto& bp = bo->getProperties();
        if (ap.size() != bp.size())
            return false;
        for (int i = 0; i < ap.size(); ++i) {
            const auto name = ap.getName(i);
            if (!bp.contains(name) || !sameVar(ap.getValueAt(i), bp[name]))
                return false;
        }
        return true;
    }
    if (a.isVoid() || b.isVoid())
        return a.isVoid() && b.isVoid();
    if (a.isString() || b.isString())
        return a.isString() && b.isString() && a.toString() == b.toString();
    if (a.isBool() != b.isBool())
        return false;
    if (a.isBool())
        return (bool)a == (bool)b;
    return std::abs((double)a - (double)b) < 1e-9;
}

namespace {

// How a revert or a state check names what it is looking at.
struct Walk {
    bool keepMine = false;
    std::vector<Conflict>* conflicts = nullptr;
};

juce::String labelOf(const juce::var& element, const juce::String& fallback) {
    for (const char* key : {"name", "displayName", "type"})
        if (const auto text = element.getProperty(key, {}).toString(); text.isNotEmpty())
            return text;
    return fallback;
}

// The key that names an array's elements: "uuid" for graph nodes, "id" for timeline entries. Empty = unkeyed.
juce::String keyFieldOf(const juce::Array<juce::var>* const arrays[3]) {
    for (const char* field : {"uuid", "id"}) {
        bool all = true, any = false;
        for (int i = 0; i < 3 && all; ++i)
            for (const auto& element : *arrays[i]) {
                any = true;
                if (!element.isObject() || !element.hasProperty(field) ||
                    element.getProperty(field, {}).toString().isEmpty()) {
                    all = false;
                    break;
                }
            }
        if (all && any)
            return field;
    }
    return {};
}

using Index = std::map<juce::String, int>;

Index indexByKey(const juce::Array<juce::var>& array, const juce::String& field) {
    Index index;
    for (int i = 0; i < array.size(); ++i)
        index.emplace(array.getReference(i).getProperty(field, {}).toString(), i);
    return index;
}

bool contains(const juce::Array<juce::var>& array, const juce::var& item) {
    for (const auto& other : array)
        if (sameVar(other, item))
            return true;
    return false;
}

bool isCounterKey(const juce::String& key) { return key.startsWith("next") && key.endsWith("Id"); }

juce::var revertAt(const juce::var& before, const juce::var& after, const juce::var& current, const Walk& walk,
                   const juce::String& part, const juce::String& setting);

// A cable or a modulation naming a node that is gone would fail the restore, so those are dropped with the node.
void dropDanglingCables(juce::DynamicObject& graph) {
    const auto nodes = graph.getProperty("nodes");
    if (nodes.getArray() == nullptr)
        return;
    std::set<int> ids;
    for (const auto& node : *nodes.getArray())
        ids.insert((int)node.getProperty("id", -1));
    const auto keepWired = [&](const char* list, const char* from, const char* to) {
        const auto wires = graph.getProperty(list);
        if (wires.getArray() == nullptr)
            return;
        juce::Array<juce::var> kept;
        for (const auto& wire : *wires.getArray())
            if (ids.count((int)wire.getProperty(from, -1)) > 0 && ids.count((int)wire.getProperty(to, -1)) > 0)
                kept.add(wire);
        graph.setProperty(list, juce::var(kept));
    };
    keepWired("connections", "src", "dst");
    keepWired("modulations", "source", "dest");
}

juce::var revertObject(const juce::var& before, const juce::var& after, const juce::var& current, const Walk& walk,
                       const juce::String& part) {
    juce::StringArray keys;
    for (const auto* object : {before.getDynamicObject(), after.getDynamicObject(), current.getDynamicObject()})
        for (const auto& property : object->getProperties())
            keys.addIfNotAlreadyThere(property.name.toString());
    auto result = std::make_unique<juce::DynamicObject>();
    for (const auto& key : keys) {
        if (isCounterKey(key)) {
            if (current.hasProperty(key))
                result->setProperty(key, current.getProperty(key, {}));
            continue;
        }
        const auto value = revertAt(before.getProperty(key, {}), after.getProperty(key, {}),
                                    current.getProperty(key, {}), walk, part, key);
        if (!value.isVoid())
            result->setProperty(key, value);
    }
    dropDanglingCables(*result);
    return juce::var(result.release());
}

juce::var revertKeyedArray(const juce::Array<juce::var>& before, const juce::Array<juce::var>& after,
                           const juce::Array<juce::var>& current, const juce::String& field, const Walk& walk,
                           const juce::String& part) {
    const auto inBefore = indexByKey(before, field), inAfter = indexByKey(after, field),
               inCurrent = indexByKey(current, field);
    juce::Array<juce::var> result;
    for (const auto& element : current) {
        const auto key = element.getProperty(field, {}).toString();
        const bool wasBefore = inBefore.count(key) > 0, isAfter = inAfter.count(key) > 0;
        if (wasBefore && isAfter) {
            result.add(revertAt(before.getReference(inBefore.at(key)), after.getReference(inAfter.at(key)), element,
                                walk, labelOf(element, part), {}));
        } else if (isAfter) { // the plan added it
            if (sameVar(element, after.getReference(inAfter.at(key))))
                continue;
            if (walk.conflicts != nullptr)
                walk.conflicts->push_back({labelOf(element, part), "the part itself"});
            if (walk.keepMine)
                result.add(element);
        } else {
            result.add(element); // the user's own, or one the user put back
        }
    }
    for (const auto& [key, at] : inBefore)
        if (inAfter.count(key) == 0 && inCurrent.count(key) == 0)
            result.insert(juce::jmin(at, result.size()), before.getReference(at)); // the plan removed it
    return juce::var(result);
}

juce::var revertSetArray(const juce::Array<juce::var>& before, const juce::Array<juce::var>& after,
                         const juce::Array<juce::var>& current) {
    juce::Array<juce::var> result;
    for (const auto& item : current)
        if (!(contains(after, item) && !contains(before, item)))
            result.add(item);
    for (const auto& item : before)
        if (!contains(after, item) && !contains(current, item))
            result.add(item);
    return juce::var(result);
}

juce::var revertArray(const juce::var& before, const juce::var& after, const juce::var& current, const Walk& walk,
                      const juce::String& part) {
    const juce::Array<juce::var>* arrays[3] = {before.getArray(), after.getArray(), current.getArray()};
    if (const auto field = keyFieldOf(arrays); field.isNotEmpty())
        return revertKeyedArray(*arrays[0], *arrays[1], *arrays[2], field, walk, part);
    return revertSetArray(*arrays[0], *arrays[1], *arrays[2]);
}

juce::var revertAt(const juce::var& before, const juce::var& after, const juce::var& current, const Walk& walk,
                   const juce::String& part, const juce::String& setting) {
    if (sameVar(after, current))
        return before;
    if (sameVar(before, after))
        return current;
    if (before.getDynamicObject() != nullptr && after.getDynamicObject() != nullptr &&
        current.getDynamicObject() != nullptr)
        return revertObject(before, after, current, walk, part);
    if (before.isArray() && after.isArray() && current.isArray())
        return revertArray(before, after, current, walk, part);
    if (sameVar(current, before))
        return current;
    if (walk.conflicts != nullptr)
        walk.conflicts->push_back({part, setting});
    return walk.keepMine ? current : before;
}

// -- the state check: where each place the plan changed stands in the project ---------------------------------------

struct Tally {
    int atAfter = 0, atBefore = 0, other = 0;
    void leaf(const juce::var& before, const juce::var& after, const juce::var& current) {
        if (sameVar(current, after))
            ++atAfter;
        else if (sameVar(current, before))
            ++atBefore;
        else
            ++other;
    }
};

void tallyAt(const juce::var& before, const juce::var& after, const juce::var& current, Tally& tally);

void tallyKeyed(const juce::Array<juce::var>& before, const juce::Array<juce::var>& after,
                const juce::Array<juce::var>& current, const juce::String& field, Tally& tally) {
    const auto inBefore = indexByKey(before, field), inAfter = indexByKey(after, field),
               inCurrent = indexByKey(current, field);
    for (const auto& [key, at] : inAfter) {
        const bool wasBefore = inBefore.count(key) > 0, here = inCurrent.count(key) > 0;
        if (wasBefore && here)
            tallyAt(before.getReference(inBefore.at(key)), after.getReference(at),
                    current.getReference(inCurrent.at(key)), tally);
        else if (!wasBefore)
            (here ? tally.atAfter : tally.atBefore)++; // the plan added it
    }
    for (const auto& [key, at] : inBefore)
        if (inAfter.count(key) == 0)
            (inCurrent.count(key) > 0 ? tally.atBefore : tally.atAfter)++; // the plan removed it
}

void tallyAt(const juce::var& before, const juce::var& after, const juce::var& current, Tally& tally) {
    if (sameVar(before, after))
        return;
    if (before.getDynamicObject() != nullptr && after.getDynamicObject() != nullptr &&
        current.getDynamicObject() != nullptr) {
        juce::StringArray keys;
        for (const auto* object : {before.getDynamicObject(), after.getDynamicObject()})
            for (const auto& property : object->getProperties())
                keys.addIfNotAlreadyThere(property.name.toString());
        for (const auto& key : keys)
            if (!isCounterKey(key))
                tallyAt(before.getProperty(key, {}), after.getProperty(key, {}), current.getProperty(key, {}), tally);
    } else if (before.isArray() && after.isArray() && current.isArray()) {
        const juce::Array<juce::var>* arrays[3] = {before.getArray(), after.getArray(), current.getArray()};
        if (const auto field = keyFieldOf(arrays); field.isNotEmpty()) {
            tallyKeyed(*arrays[0], *arrays[1], *arrays[2], field, tally);
            return;
        }
        for (const auto& item : *arrays[1])
            if (!contains(*arrays[0], item))
                (contains(*arrays[2], item) ? tally.atAfter : tally.atBefore)++;
        for (const auto& item : *arrays[0])
            if (!contains(*arrays[1], item))
                (contains(*arrays[2], item) ? tally.atBefore : tally.atAfter)++;
    } else {
        tally.leaf(before, after, current);
    }
}

} // namespace

juce::var revert(const juce::var& before, const juce::var& after, const juce::var& current, bool keepMine,
                 std::vector<Conflict>* conflicts) {
    Walk walk;
    walk.keepMine = keepMine;
    walk.conflicts = conflicts;
    return revertAt(before, after, current, walk, {}, {});
}

PlanState stateOf(const juce::var& before, const juce::var& after, const juce::var& current) {
    Tally tally;
    tallyAt(before, after, current, tally);
    // None of its values where it put them and none back where it found them: a later card, a hand edit or an
    // "Undo, keep mine" set them all. Only the card's own last action can say which, so the caller keeps its phase.
    if (tally.atAfter == 0 && tally.atBefore == 0 && tally.other > 0)
        return PlanState::elsewhere;
    if (tally.atAfter == 0)
        return tally.atBefore + tally.other == 0 ? PlanState::applied : PlanState::undone;
    return tally.atBefore == 0 && tally.other == 0 ? PlanState::applied : PlanState::changed;
}

juce::var PlanSnapshot::asVar() const {
    auto* object = new juce::DynamicObject();
    object->setProperty("graph", graph);
    object->setProperty("timeline", timeline);
    object->setProperty("macros", macros);
    object->setProperty("tempo", tempo);
    object->setProperty("songKey", songKey);
    return juce::var(object);
}

PlanSnapshot PlanSnapshot::fromVar(const juce::var& whole) {
    PlanSnapshot snapshot;
    snapshot.graph = whole.getProperty("graph", {});
    snapshot.timeline = whole.getProperty("timeline", {});
    snapshot.macros = whole.getProperty("macros", {});
    snapshot.tempo = whole.getProperty("tempo", 120.0);
    snapshot.songKey = whole.getProperty("songKey", {});
    return snapshot;
}

} // namespace synth::planrevert
