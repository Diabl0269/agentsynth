#include "ParamNameRepair.h"

#include "../../Modules/ModuleBase.h"
#include "../AIStateMapper/AIStateMapper.h"
#include "Timeline/TimelineOps.h"

#include <map>
#include <memory>

namespace synth::projectgenerate {

namespace {

// Lower case, no underscores or dashes: "filter_type" and "filterType" compare equal.
juce::String squash(const juce::String& key) { return key.toLowerCase().removeCharacters("_- "); }

// The squashed key without a trailing "id" and without trailing digits ("cutoff_1" -> "cutoff", "filterType_id" ->
// "filtertype"); empty when nothing is left.
juce::String strip(const juce::String& key) {
    juce::String s = squash(key);
    while (s.isNotEmpty() && juce::CharacterFunctions::isDigit(s.getLastCharacter()))
        s = s.dropLastCharacters(1);
    if (s.length() > 2 && s.endsWith("id"))
        s = s.dropLastCharacters(2);
    return s;
}

// The squashed key without any run of filler a model tacks on after a real id: "attackDiv_placeholder" ->
// "attackdiv", "cutoff_value_1" -> "cutoff". Never strips the key down to nothing.
juce::String stripFiller(const juce::String& key) {
    static const char* const fillers[] = {"placeholder", "parameter", "param", "value", "name", "id"};
    juce::String s = squash(key);
    for (bool changed = true; changed;) {
        changed = false;
        while (s.isNotEmpty() && juce::CharacterFunctions::isDigit(s.getLastCharacter())) {
            s = s.dropLastCharacters(1);
            changed = true;
        }
        for (const char* filler : fillers) {
            const juce::String f(filler);
            if (s.length() > f.length() && s.endsWith(f)) {
                s = s.dropLastCharacters(f.length());
                changed = true;
            }
        }
    }
    return s;
}

// The real parameter ids of a module type, and the ids it still adopts from old saves, remembered for the run of one
// plan.
class ParamIds {
public:
    const juce::StringArray& of(const juce::String& type) { return entry(type).ids; }

    // A key the module drops but still reads (old saves): never an invented name, so never left out.
    bool isLegacy(const juce::String& type, const juce::String& key) {
        return entry(type).legacy != nullptr && entry(type).legacy->isLegacyParamId(key);
    }

private:
    struct Entry {
        juce::StringArray ids;
        std::unique_ptr<juce::AudioProcessor> module;
        const ModuleBase* legacy = nullptr;
    };

    Entry& entry(const juce::String& type) {
        auto found = cache.find(type);
        if (found != cache.end())
            return found->second;
        Entry e;
        if (auto module = AIStateMapper::createModule(type)) {
            for (auto* param : module->getParameters())
                if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(param))
                    e.ids.add(ranged->paramID);
            e.legacy = dynamic_cast<const ModuleBase*>(module.get());
            e.module = std::move(module);
        }
        return cache.emplace(type, std::move(e)).first->second;
    }

    std::map<juce::String, Entry> cache;
};

// How many real ids a key could be a spelling of, and the one it is when that is exactly one.
struct Match {
    int count = 0;
    juce::String id;
};

Match matchFor(const juce::String& key, const juce::StringArray& real) {
    const juce::String squashed = squash(key);
    const juce::String stripped = strip(key);
    const juce::String bare = stripFiller(key);
    Match match;
    for (const auto& id : real) {
        const juce::String candidate = squash(id);
        if (candidate != squashed && candidate != stripped && candidate != bare)
            continue;
        if (match.count == 0 || match.id != id)
            ++match.count;
        match.id = id;
    }
    return match;
}

// The one real id `key` is a spelling of, or empty when none or several are.
juce::String realIdFor(const juce::String& key, const juce::StringArray& real) {
    const Match match = matchFor(key, real);
    return match.count == 1 ? match.id : juce::String();
}

void repairParams(const juce::var& params, const juce::String& type, ParamIds& ids, juce::StringArray& notes) {
    auto* object = params.getDynamicObject();
    if (object == nullptr || type.isEmpty())
        return;
    const juce::StringArray& real = ids.of(type);
    if (real.isEmpty())
        return;
    std::vector<std::pair<juce::String, juce::String>> renames;
    juce::StringArray dropped;
    for (const auto& entry : object->getProperties()) {
        const juce::String key = entry.name.toString();
        if (real.contains(key))
            continue;
        const Match match = matchFor(key, real);
        if (match.count == 1 && !object->hasProperty(match.id))
            renames.emplace_back(key, match.id);
        else if (match.count == 0 && !ids.isLegacy(type, key))
            dropped.add(key); // names nothing on this module: one stray name must not cost the whole plan
    }
    for (const auto& key : dropped) {
        object->removeProperty(key);
        notes.add("the parameter \"" + key + "\" was left out: " + type + " has no parameter of that name");
    }
    for (const auto& [key, id] : renames) {
        if (object->hasProperty(id))
            continue; // two invented spellings of one parameter: the first wins, the validator names the other
        // A copy: getProperty returns a reference into the object's own storage, which adding a property may move.
        const juce::var value = object->getProperty(key);
        object->setProperty(id, value);
        object->removeProperty(key);
        notes.add("the parameter \"" + key + "\" was read as \"" + id + "\" on a " + type);
    }
}

} // namespace

void repairInventedParamNames(juce::var& root, juce::StringArray& notes) {
    auto* rootObject = root.getDynamicObject();
    if (rootObject == nullptr)
        return;
    ParamIds ids;
    std::map<juce::String, juce::String> typeOfNode; // patch node id -> module type, for a modulation's "destParam"
    if (auto* nodes = rootObject->getProperty("nodes").getArray())
        for (const auto& node : *nodes) {
            const juce::String type = node.getProperty("type", {}).toString();
            typeOfNode[node.getProperty("id", {}).toString()] = type;
            repairParams(node.getProperty("params", {}), type, ids, notes);
        }
    if (auto* mods = rootObject->getProperty("modulations").getArray())
        for (const auto& mod : *mods) {
            auto* object = mod.getDynamicObject();
            const auto type = typeOfNode.find(mod.getProperty("dest", {}).toString());
            if (object == nullptr || type == typeOfNode.end() || !mod.getProperty("destParam", {}).isString())
                continue;
            const juce::String key = mod.getProperty("destParam", {}).toString();
            const juce::StringArray& real = ids.of(type->second);
            if (real.isEmpty() || real.contains(key))
                continue;
            if (const juce::String id = realIdFor(key, real); id.isNotEmpty()) {
                object->setProperty("destParam", id);
                notes.add("the modulation target \"" + key + "\" was read as \"" + id + "\" on a " + type->second);
            }
        }
    if (auto* ops = rootObject->getProperty("timelineOps").getArray())
        for (const auto& op : *ops) {
            if (op.getProperty("op", {}).toString() != "addInstrumentTrack")
                continue;
            repairParams(op.getProperty("instrumentParams", {}), op.getProperty("instrument", {}).toString(), ids,
                         notes);
            if (auto* inserts = op.getProperty("inserts", {}).getArray())
                for (const auto& insert : *inserts)
                    repairParams(insert.getProperty("params", {}), insert.getProperty("type", {}).toString(), ids,
                                 notes);
        }
}

namespace {

juce::String opKind(const juce::var& op) { return op.getProperty("op", {}).toString(); }
juce::String opName(const juce::var& op) { return op.getProperty("name", {}).toString(); }

// What the other ops say about the tracks: whether any names one by index (then none may be left out, as the
// indices would shift), whether the plan writes clips at all, and which names get one.
struct TrackTargets {
    bool byIndex = false;
    bool placesClips = false;
    juce::StringArray names;

    bool has(const juce::String& name) const { return names.contains(name, true); }
};

TrackTargets targetsOf(const juce::Array<juce::var>& ops) {
    TrackTargets targets;
    for (const auto& op : ops) {
        const juce::var track = op.getProperty("track", {});
        targets.byIndex = targets.byIndex || track.isObject();
        targets.placesClips = targets.placesClips || opKind(op) == "placeClips";
        if (track.isString())
            targets.names.add(track.toString());
    }
    return targets;
}

int newTrackNamed(const juce::Array<juce::var>& ops, const juce::String& name) {
    for (int i = 0; i < ops.size(); ++i)
        if (opKind(ops[i]) == "addInstrumentTrack" && opName(ops[i]).equalsIgnoreCase(name))
            return i;
    return -1;
}

// A plain track no clips go to, whose name is a word of a new instrument track's ("Bass" beside "Dark Bass").
bool isEmptyShortName(const juce::Array<juce::var>& ops, const juce::String& name, const TrackTargets& targets) {
    if (!targets.placesClips || name.isEmpty() || targets.has(name))
        return false;
    for (const auto& op : ops)
        if (opKind(op) == "addInstrumentTrack" && opName(op).containsWholeWordIgnoreCase(name))
            return true;
    return false;
}

// An "addTrack" carrying the "instrumentId" of an earlier new track is a second, short name for that track.
bool nameByInstrumentId(juce::Array<juce::var>& ops, int index, const TrackTargets& targets, juce::StringArray& notes) {
    const juce::var add = ops[index];
    const juce::var id = add.getProperty("instrumentId", {});
    const juce::String name = opName(add);
    if (id.isVoid() || name.isEmpty())
        return false;
    for (int i = 0; i < index; ++i) {
        const juce::var earlier = ops[i];
        if (opKind(earlier) != "addInstrumentTrack" || !earlier.getProperty("instrumentId", {}).equals(id) ||
            earlier.getProperty("instrument", {}) != add.getProperty("instrument", {}))
            continue;
        const int taken = newTrackNamed(ops, name);
        if (targets.has(opName(earlier)) || (taken >= 0 && taken != i))
            return false;
        notes.add("the new track \"" + opName(earlier) + "\" was called \"" + name + "\", the name its notes use");
        // Renamed on a clone: in a "song" answer the op objects are the caller's, and apply reads them again.
        juce::DynamicObject::Ptr renamed = earlier.getDynamicObject()->clone().release();
        renamed->setProperty("name", name);
        ops.set(i, juce::var(renamed.get()));
        return true;
    }
    return false;
}

// True when ops[index] adds nothing but a failure or a silent part; says why in `notes`.
bool leaveOut(juce::Array<juce::var>& ops, int index, const TrackTargets& targets, juce::StringArray& notes) {
    const juce::var op = ops[index];
    const juce::String kind = opKind(op);
    const juce::String name = opName(op);
    if (kind == "writeLane" && !op.hasProperty("points")) {
        notes.add("an automation lane with no points was left out");
        return true;
    }
    if (targets.byIndex)
        return false;
    if (kind == "addTrack" && op.hasProperty("instrument"))
        return nameByInstrumentId(ops, index, targets, notes);
    if (kind == "addTrack" && op.getProperty("kind", "midi").toString() == "midi" &&
        (newTrackNamed(ops, name) >= 0 || isEmptyShortName(ops, name, targets))) {
        notes.add("the plain track \"" + name + "\" repeating a new instrument track was left out");
        return true;
    }
    if (kind != "addInstrumentTrack" || !targets.placesClips || targets.has(name))
        return false;
    const juce::String type = op.getProperty("instrument", {}).toString();
    bool instrument = false;
    for (const char* candidate : TimelineOps::kAuthorableInstrumentTypes)
        instrument = instrument || type == candidate;
    if (instrument || AIStateMapper::createModule(type) == nullptr)
        return false;
    notes.add("the track \"" + name + "\" was left out: " + type +
              " is an effect, not an instrument, and it had no notes");
    return true;
}

void movePoly(juce::DynamicObject& op, juce::StringArray& notes) {
    auto* params = op.getProperty("instrumentParams").getDynamicObject();
    if (params == nullptr || !params->hasProperty("poly"))
        return;
    if (!op.hasProperty("poly"))
        op.setProperty("poly", (bool)params->getProperty("poly") || (double)params->getProperty("poly") > 0.5);
    params->removeProperty("poly");
    notes.add("\"poly\" inside the instrument parameters was moved to the track");
}

// Whether a cable, a modulation or a lane of `root` names a module this new-track op would create.
bool isWiredTo(const juce::var& root, const juce::Array<juce::var>& ops, const juce::var& op) {
    juce::StringArray ids;
    auto add = [&ids](const juce::var& id) {
        if (!id.isVoid())
            ids.add(id.toString());
    };
    add(op.getProperty("instrumentId", {}));
    add(op.getProperty("nodeId", {}));
    add(op.getProperty("envelope", {}).getProperty("id", {}));
    if (const auto* inserts = op.getProperty("inserts", {}).getArray())
        for (const auto& insert : *inserts)
            add(insert.getProperty("id", {}));
    auto names = [&ids](const juce::var& list, const char* from, const char* to) {
        if (const auto* items = list.getArray())
            for (const auto& item : *items)
                if (ids.contains(item.getProperty(from, {}).toString()) ||
                    ids.contains(item.getProperty(to, {}).toString()))
                    return true;
        return false;
    };
    if (names(root.getProperty("connections", {}), "src", "dst") ||
        names(root.getProperty("modulations", {}), "source", "dest"))
        return true;
    for (const auto& other : ops)
        if (opKind(other) == "writeLane" && ids.contains(other.getProperty("nodeId", {}).toString()))
            return true;
    return false;
}

// Numbers a repeated new-track name; in a plan with clips, a repeat that no clips go to and nothing is wired to
// is left out instead.
void numberRepeats(const juce::var& root, juce::Array<juce::var>& ops, const TrackTargets& targets,
                   juce::StringArray& notes) {
    juce::StringArray names;
    for (int i = 0; i < ops.size(); ++i) {
        auto* op = ops[i].getDynamicObject();
        if (op == nullptr || opKind(ops[i]) != "addInstrumentTrack")
            continue;
        movePoly(*op, notes);
        const juce::String name = opName(ops[i]);
        if (name.isEmpty())
            continue;
        juce::String unique = name;
        for (int n = 2; names.contains(unique, true); ++n)
            unique = name + " " + juce::String(n);
        if (unique != name && targets.placesClips && !targets.byIndex && !targets.has(unique) &&
            !isWiredTo(root, ops, ops[i])) {
            notes.add("the track \"" + name + "\" restated with no notes of its own was left out");
            ops.remove(i--);
            continue;
        }
        names.add(unique);
        if (unique != name) {
            op->setProperty("name", unique);
            notes.add("a second new track named \"" + name + "\" was called \"" + unique + "\"");
        }
    }
}

} // namespace

void repairTrackOpSlips(juce::var& root, juce::StringArray& notes) {
    if (root.getProperty("timelineOps", {}).getArray() == nullptr)
        return;
    auto& ops = *root.getProperty("timelineOps", {}).getArray();
    const TrackTargets targets = targetsOf(ops);
    for (int i = 0; i < ops.size(); ++i)
        if (leaveOut(ops, i, targets, notes))
            ops.remove(i--);
    numberRepeats(root, ops, targets, notes);
}

} // namespace synth::projectgenerate
