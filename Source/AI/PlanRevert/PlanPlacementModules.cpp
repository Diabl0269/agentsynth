#include "PlanPlacement.h"

#include <cmath>
#include <functional>

// Concern: the modules of PlanPlacement: what a plan's track ops give out, and what goes when such a track is not
// built.
namespace synth::planplace {

namespace {

bool readId(const juce::var& v, juce::uint32& out) {
    if (!(v.isInt() || v.isInt64() || v.isDouble()))
        return false;
    const auto value = (double)v;
    if (!(value >= 0.0 && value <= 4294967295.0) || value != std::floor(value))
        return false;
    out = (juce::uint32)value;
    return true;
}

bool names(const juce::var& object, const char* key, const std::set<juce::uint32>& ids) {
    juce::uint32 id = 0;
    return readId(object.getProperty(key, {}), id) && ids.count(id) > 0;
}

struct Links {
    std::set<juce::uint32> from, to;
};

// The ids that start and end a cable or a modulation of the patch.
Links linksOf(const juce::DynamicObject& root) {
    Links links;
    const auto read = [&](const char* list, const char* source, const char* dest) {
        if (const auto* entries = root.getProperty(list).getArray())
            for (const auto& entry : *entries) {
                juce::uint32 id = 0;
                if (readId(entry.getProperty(source, {}), id))
                    links.from.insert(id);
                if (readId(entry.getProperty(dest, {}), id))
                    links.to.insert(id);
            }
    };
    read("connections", "src", "dst");
    read("modulations", "source", "dest");
    return links;
}

void dropWhere(juce::DynamicObject& root, const char* list, const std::function<bool(const juce::var&)>& drop) {
    if (auto* entries = root.getProperty(list).getArray())
        for (int i = entries->size(); --i >= 0;)
            if (drop(entries->getReference(i)))
                entries->remove(i);
}

} // namespace

std::set<juce::uint32> moduleIdsOf(const juce::var& op) {
    std::set<juce::uint32> ids;
    const auto add = [&ids](const juce::var& v) {
        if (juce::uint32 id = 0; readId(v, id))
            ids.insert(id);
    };
    add(op.getProperty("instrumentId", {}));
    add(op.getProperty("envelope", {}).getProperty("id", {}));
    if (const auto* inserts = op.getProperty("inserts", {}).getArray())
        for (const auto& insert : *inserts)
            add(insert.getProperty("id", {}));
    return ids;
}

void dropModules(juce::DynamicObject& root, std::set<juce::uint32> gone, const std::set<juce::uint32>& live) {
    // A new module goes when it had a feed and lost every one, or fed something and feeds nothing now; that can leave
    // the next one hanging, so this repeats until nothing changes.
    const auto before = linksOf(root);
    for (bool changed = true; changed;) {
        changed = false;
        dropWhere(root, "connections", [&](const auto& c) { return names(c, "src", gone) || names(c, "dst", gone); });
        dropWhere(root, "modulations",
                  [&](const auto& m) { return names(m, "source", gone) || names(m, "dest", gone); });
        const auto now = linksOf(root);
        dropWhere(root, "nodes", [&](const juce::var& node) {
            juce::uint32 id = 0;
            if (!readId(node.getProperty("id", {}), id) || live.count(id) > 0)
                return false; // an edit of a module that is there
            const bool lostFeed = before.to.count(id) > 0 && now.to.count(id) == 0;
            const bool lostUse = before.from.count(id) > 0 && now.from.count(id) == 0;
            if (!lostFeed && !lostUse)
                return false;
            gone.insert(id);
            changed = true;
            return true;
        });
    }
    dropWhere(root, "timelineOps", [&](const juce::var& op) {
        return op.getProperty("op", {}).toString() == "writeLane" && names(op, "nodeId", gone);
    });
    if (const auto* members = root.getProperty("module").getProperty("members", {}).getArray())
        for (const auto& member : *members)
            if (juce::uint32 id = 0; readId(member, id) && gone.count(id) > 0) {
                root.removeProperty("module");
                break;
            }

    const char* patchKeys[] = {"nodes", "connections", "remove", "modulations", "removeModulations"};
    for (const auto* key : patchKeys)
        if (const auto* list = root.getProperty(key).getArray(); list != nullptr && !list->isEmpty())
            return;
    for (const auto* key : patchKeys)
        root.removeProperty(key);
}

bool changesSoundOf(const juce::var& plan, const TrackInfo& track) {
    struct Field {
        const char *list, *key;
    };
    const Field fields[] = {{"nodes", "id"},
                            {"connections", "src"},
                            {"connections", "dst"},
                            {"modulations", "source"},
                            {"modulations", "dest"},
                            {"removeModulations", "source"},
                            {"removeModulations", "dest"}};
    for (const auto& field : fields)
        if (const auto* list = plan.getProperty(field.list, {}).getArray())
            for (const auto& entry : *list)
                if (names(entry, field.key, track.modules))
                    return true;
    if (const auto* removed = plan.getProperty("remove", {}).getArray())
        for (const auto& entry : *removed)
            if (juce::uint32 id = 0; readId(entry, id) && track.modules.count(id) > 0)
                return true;
    if (const auto* ops = plan.getProperty("timelineOps", {}).getArray())
        for (const auto& op : *ops)
            if (track.moduleUuids.count(op.getProperty("nodeUuid", {}).toString()) > 0)
                return true;
    return false;
}

} // namespace synth::planplace
