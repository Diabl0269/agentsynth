#include "PlanTrackRename.h"

#include "Timeline/UniqueTrackName.h"

#include <map>

namespace synth::planrevert {

namespace {

juce::Array<juce::var>* opsOf(const juce::var& plan) { return plan.getProperty("timelineOps", {}).getArray(); }

bool createsTrack(const juce::String& op) { return op == "addTrack" || op == "addInstrumentTrack"; }

} // namespace

TrackRenames renameClashingTracks(const juce::var& plan, const std::vector<juce::String>& existing) {
    TrackRenames result;
    result.plan = juce::JSON::parse(juce::JSON::toString(plan, true)); // a deep copy: the saved plan stays as it was
    auto* ops = opsOf(result.plan);
    if (ops == nullptr)
        return result;

    // Pass 1: every new track's name, and the free name a clashing one moves to (no two new tracks share a name).
    std::vector<juce::String> taken = existing;
    std::map<juce::String, juce::String> moved;
    for (const auto& op : *ops) {
        if (!createsTrack(op.getProperty("op", {}).toString()))
            continue;
        const auto name = op.getProperty("name", {}).toString();
        if (moved.count(name) > 0)
            continue;
        const auto free = uniqueNameAmong(name, taken);
        moved[name] = free;
        taken.push_back(free);
        if (free != name)
            result.renames.emplace_back(name, free);
    }
    if (result.renames.empty())
        return result;

    // Pass 2: every field that names one of them. A track named by index is left alone.
    auto renameField = [&moved](juce::DynamicObject& object, const juce::Identifier& field) {
        const auto value = object.getProperty(field);
        if (value.isString())
            if (const auto found = moved.find(value.toString()); found != moved.end())
                object.setProperty(field, found->second);
    };
    for (const auto& op : *ops) {
        auto* object = op.getDynamicObject();
        if (object == nullptr)
            continue;
        const auto kind = op.getProperty("op", {}).toString();
        if (createsTrack(kind))
            renameField(*object, "name");
        else if (kind == "placeClips" || kind == "placeMidiClip")
            renameField(*object, "track");
        else if (kind == "clearRange")
            if (auto* names = op.getProperty("tracks", {}).getArray())
                for (auto& entry : *names)
                    if (const auto found = moved.find(entry.toString()); entry.isString() && found != moved.end())
                        entry = found->second;
    }
    return result;
}

juce::String addedOnTopNotice(const TrackRenames& renames) {
    if (renames.renames.empty())
        return {};
    juce::StringArray names;
    for (const auto& pair : renames.renames)
        names.add(pair.second);
    return "Added on top: this song's tracks were still there, so the new ones are named " +
           names.joinIntoString(", ") + ". One Undo takes it back.";
}

} // namespace synth::planrevert
