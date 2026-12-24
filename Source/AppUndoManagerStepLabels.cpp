// Concern: the plain name of each undo step, read off what the step changed. A label never needs the caller to name
// the edit, so every recorded step has one, whichever of the record* entry points pushed it. The diffs are cheap: graph
// snapshots share every unchanged node object (GraphSnapshotCache), so most nodes are equal by identity.
#include "AppUndoManagerStepLabels.h"
#include "AudioEngine/GraphSnapshotCache.h"
#include "Transport/TransportDoc.h"
#include <functional>
#include <map>

namespace undo_label {

namespace {

constexpr juce::juce_wchar kSeparator = 0x1f; // never typed into a name; splits label, detail, weight and id

const juce::Array<juce::var>& arrayOf(const juce::var& v, const char* key) {
    static const juce::Array<juce::var> none;
    const auto* a = v.getProperty(key, juce::var()).getArray();
    return a != nullptr ? *a : none;
}

const juce::Array<juce::var>& asArray(const juce::var& v) {
    static const juce::Array<juce::var> none;
    const auto* a = v.getArray();
    return a != nullptr ? *a : none;
}

bool same(const juce::var& a, const juce::var& b) {
    if (a.getDynamicObject() != nullptr && a.getDynamicObject() == b.getDynamicObject())
        return true;
    return synth::sameJson(a, b);
}

using Keyed = std::map<juce::String, juce::var>;

Keyed byKey(const juce::Array<juce::var>& items, const char* key) {
    Keyed out;
    for (const auto& item : items)
        out[item.getProperty(key, juce::var()).toString()] = item;
    return out;
}

// What changed between two keyed lists: the first item added, removed or changed, in list order.
struct ListDiff {
    int added = 0, removed = 0, changed = 0;
    juce::var firstAdded, firstRemoved, changedBefore, changedAfter;
};

ListDiff diffLists(const juce::Array<juce::var>& before, const juce::Array<juce::var>& after, const char* key) {
    ListDiff d;
    const auto was = byKey(before, key);
    const auto now = byKey(after, key);
    for (const auto& item : after) {
        const auto it = was.find(item.getProperty(key, juce::var()).toString());
        if (it == was.end()) {
            if (d.added++ == 0)
                d.firstAdded = item;
        } else if (!same(it->second, item) && d.changed++ == 0) {
            d.changedBefore = it->second;
            d.changedAfter = item;
        }
    }
    for (const auto& item : before)
        if (now.count(item.getProperty(key, juce::var()).toString()) == 0 && d.removed++ == 0)
            d.firstRemoved = item;
    return d;
}

// "Add note" for one, "Add 3 notes" for several: `many` holds a # where the count goes.
juce::String plural(int n, const juce::String& one, const juce::String& many) {
    return n == 1 ? one : many.replace("#", juce::String(n));
}

// ---- Graph ----

juce::String nodeName(const juce::var& node, juce::AudioProcessorGraph* live) {
    if (live != nullptr) {
        const auto id = juce::AudioProcessorGraph::NodeID((juce::uint32)(int)node.getProperty("id", 0));
        if (auto* n = live->getNodeForId(id)) {
            const auto display = n->properties["displayName"].toString();
            if (display.isNotEmpty())
                return display;
            if (auto* p = n->getProcessor(); p != nullptr && p->getName().isNotEmpty())
                return p->getName();
        }
    }
    const auto display = node.getProperty("displayName", juce::var()).toString();
    return display.isNotEmpty() ? display : node.getProperty("type", "module").toString();
}

juce::String paramName(const juce::var& node, const juce::String& paramId, juce::AudioProcessorGraph* live) {
    if (live != nullptr) {
        const auto id = juce::AudioProcessorGraph::NodeID((juce::uint32)(int)node.getProperty("id", 0));
        if (auto* n = live->getNodeForId(id); n != nullptr && n->getProcessor() != nullptr)
            for (auto* p : n->getProcessor()->getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p);
                    withId && withId->paramID == paramId)
                    return p->getName(48);
    }
    return paramId;
}

// The one parameter a node's edit changed, or empty when it changed several or none.
juce::String onlyChangedParam(const juce::var& before, const juce::var& after) {
    const auto* b = before.getProperty("params", juce::var()).getDynamicObject();
    const auto* a = after.getProperty("params", juce::var()).getDynamicObject();
    if (a == nullptr)
        return {};
    juce::String found;
    for (const auto& prop : a->getProperties()) {
        const auto old = b != nullptr ? b->getProperty(prop.name) : juce::var();
        if (old == prop.value)
            continue;
        if (found.isNotEmpty())
            return {};
        found = prop.name.toString();
    }
    return found;
}

// A channel's mute or solo (a mixer strip, or a track header's M or S on the channel it drives) by the words the
// button says: its mute is the "Muted" parameter, its solo the "solo" flag of its state.
StepLabel channelSwitchLabel(const juce::var& before, const juce::var& after, const juce::String& param,
                             juce::AudioProcessorGraph* live, const juce::String& name) {
    const auto stateBefore = before.getProperty("state", {}), stateAfter = after.getProperty("state", {});
    const auto uuid = after.getProperty("uuid", {}).toString();
    if (stateAfter.isObject() && stateBefore.getProperty("solo", {}) != stateAfter.getProperty("solo", {}))
        return {(bool)stateAfter.getProperty("solo", false) ? "Solo channel" : "Unsolo channel", name, kValue, uuid};
    if (param.isNotEmpty() && paramName(after, param, live).equalsIgnoreCase("Muted"))
        return {(double)after.getProperty("params", {}).getProperty(param, 0.0) > 0.5 ? "Mute channel"
                                                                                      : "Unmute channel",
                name, kValue, uuid};
    return {};
}

StepLabel changedNodeLabel(const juce::var& before, const juce::var& after, int changedCount,
                           juce::AudioProcessorGraph* live) {
    const auto name = nodeName(after, live);
    if (changedCount == 1)
        if (auto channel = channelSwitchLabel(before, after, onlyChangedParam(before, after), live, name);
            channel.text.isNotEmpty())
            return channel;
    const bool moved = !same(before.getProperty("position", {}), after.getProperty("position", {}));
    const bool params = !same(before.getProperty("params", {}), after.getProperty("params", {}));
    if (moved && !params)
        return {plural(changedCount, "Move module", "Move # modules"), changedCount == 1 ? name : juce::String(),
                kMove};
    if (before.getProperty("displayName", {}) != after.getProperty("displayName", {}))
        return {"Rename module", name, kItem};
    if (params && changedCount == 1) {
        const auto param = onlyChangedParam(before, after);
        if (param.isNotEmpty())
            return {"Change " + paramName(after, param, live), name, kValue};
    }
    if (params)
        return {"Change settings", changedCount == 1 ? name : juce::String(), kValue};
    return {"Edit module", changedCount == 1 ? name : juce::String(), kValue};
}

} // namespace

StepLabel forGraph(const juce::var& before, const juce::var& after, juce::AudioProcessorGraph* live) {
    const auto nodes = diffLists(arrayOf(before, "nodes"), arrayOf(after, "nodes"), "uuid");
    if (nodes.added > 0)
        return {plural(nodes.added, "Add module", "Add # modules"),
                nodes.added == 1 ? nodeName(nodes.firstAdded, live) : juce::String(), kItem};
    if (nodes.removed > 0)
        return {plural(nodes.removed, "Delete module", "Delete # modules"),
                nodes.removed == 1 ? nodeName(nodes.firstRemoved, nullptr) : juce::String(), kItem};
    const auto& cablesBefore = arrayOf(before, "connections");
    const auto& cablesAfter = arrayOf(after, "connections");
    if (cablesAfter.size() > cablesBefore.size())
        return {"Connect cable", {}, kCable};
    if (cablesAfter.size() < cablesBefore.size())
        return {"Remove cable", {}, kCable};
    const auto& modsBefore = arrayOf(before, "modulations");
    const auto& modsAfter = arrayOf(after, "modulations");
    if (modsAfter.size() > modsBefore.size())
        return {"Add modulation", {}, kCable};
    if (modsAfter.size() < modsBefore.size())
        return {"Remove modulation", {}, kCable};
    if (nodes.changed > 0)
        return changedNodeLabel(nodes.changedBefore, nodes.changedAfter, nodes.changed, live);
    if (!same(before.getProperty("modulations", {}), after.getProperty("modulations", {})))
        return {"Change modulation amount", {}, kValue};
    if (!same(before.getProperty("connections", {}), after.getProperty("connections", {})))
        return {"Reroute cable", {}, kCable};
    return {"Edit modules", {}, kFallback};
}

namespace {

// ---- Timeline ----

StepLabel clipLabel(const juce::var& before, const juce::var& after, const juce::String& track) {
    const auto& notesBefore = arrayOf(before, "notes");
    const auto& notesAfter = arrayOf(after, "notes");
    if (notesAfter.size() > notesBefore.size())
        return {plural(notesAfter.size() - notesBefore.size(), "Add note", "Add # notes"), track, kItem};
    if (notesAfter.size() < notesBefore.size())
        return {plural(notesBefore.size() - notesAfter.size(), "Delete note", "Delete # notes"), track, kItem};
    if (!same(before.getProperty("notes", {}), after.getProperty("notes", {})))
        return {"Edit notes", track, kValue};
    if (before.getProperty("startBeat", {}) != after.getProperty("startBeat", {}))
        return {"Move clip", track, kMove};
    if (before.getProperty("lengthBeats", {}) != after.getProperty("lengthBeats", {}))
        return {"Resize clip", track, kMove};
    if (before.getProperty("name", {}) != after.getProperty("name", {}))
        return {"Rename clip", track, kItem};
    if (before.getProperty("assetRef", {}) != after.getProperty("assetRef", {})) // Reverse, Relink audio
        return {"Change clip audio", track, kItem};
    if (before.getProperty("gainDb", {}) != after.getProperty("gainDb", {})) // the gain handle, keys, Normalize
        return {"Change clip gain", track, kValue};
    return {"Edit clip", track, kValue};
}

StepLabel trackLabel(const juce::var& before, const juce::var& after) {
    const auto name = after.getProperty("name", {}).toString();
    const auto clips = diffLists(arrayOf(before, "clips"), arrayOf(after, "clips"), "id");
    if (clips.added > 0)
        return {plural(clips.added, "Add clip", "Add # clips"), name, kItem};
    if (clips.removed > 0)
        return {plural(clips.removed, "Delete clip", "Delete # clips"), name, kItem};
    if (clips.changed > 1)
        return {"Edit " + juce::String(clips.changed) + " clips", name, kMove};
    if (clips.changed == 1)
        return clipLabel(clips.changedBefore, clips.changedAfter, name);
    const auto lanes = diffLists(arrayOf(before, "lanes"), arrayOf(after, "lanes"), "id");
    if (lanes.added > 0)
        return {"Add automation lane", name, kItem};
    if (lanes.removed > 0)
        return {"Delete automation lane", name, kItem};
    if (lanes.changed > 0)
        return {"Edit automation", name, kValue};
    if (before.getProperty("name", {}) != after.getProperty("name", {}))
        return {"Rename track", name, kItem};
    if (before.getProperty("muted", {}) != after.getProperty("muted", {}))
        return {(bool)after.getProperty("muted", false) ? "Mute track" : "Unmute track", name, kValue};
    if (before.getProperty("soloed", {}) != after.getProperty("soloed", {}))
        return {(bool)after.getProperty("soloed", false) ? "Solo track" : "Unsolo track", name, kValue};
    if (before.getProperty("armed", {}) != after.getProperty("armed", {}))
        return {(bool)after.getProperty("armed", false) ? "Arm track" : "Disarm track", name, kValue};
    if (before.getProperty("colourArgb", {}) != after.getProperty("colourArgb", {}))
        return {"Change track colour", name, kValue};
    return {"Edit track", name, kValue};
}

} // namespace

StepLabel forTimeline(const juce::var& before, const juce::var& after) {
    const auto tracks = diffLists(arrayOf(before, "tracks"), arrayOf(after, "tracks"), "id");
    if (tracks.added > 0)
        return {plural(tracks.added, "Add track", "Add # tracks"),
                tracks.added == 1 ? tracks.firstAdded.getProperty("name", {}).toString() : juce::String(), kTrack};
    if (tracks.removed > 0)
        return {plural(tracks.removed, "Delete track", "Delete # tracks"),
                tracks.removed == 1 ? tracks.firstRemoved.getProperty("name", {}).toString() : juce::String(), kTrack};
    if (tracks.changed == 0 && !same(before.getProperty("tracks", {}), after.getProperty("tracks", {})))
        return {"Reorder tracks", {}, kMove};
    if (tracks.changed > 0) {
        auto label = trackLabel(tracks.changedBefore, tracks.changedAfter);
        if (tracks.changed > 1)
            label.detail = juce::String(tracks.changed) + " tracks";
        return label;
    }
    const auto markers = diffLists(arrayOf(before, "markers"), arrayOf(after, "markers"), "id");
    if (markers.added > 0)
        return {"Add marker", {}, kItem};
    if (markers.removed > 0)
        return {"Delete marker", {}, kItem};
    if (markers.changed > 0)
        return {"Edit marker", {}, kValue};
    if (!same(before.getProperty("sections", {}), after.getProperty("sections", {})))
        return {"Edit sections", {}, kItem};
    return {"Edit timeline", {}, kFallback};
}

StepLabel forMacros(const juce::var& before, const juce::var& after) {
    const auto macros = diffLists(asArray(before), asArray(after), "id");
    if (macros.added > 0)
        return {"Group into macro", macros.firstAdded.getProperty("name", {}).toString(), kItem};
    if (macros.removed > 0)
        return {"Ungroup macro", macros.firstRemoved.getProperty("name", {}).toString(), kItem};
    if (macros.changed == 0)
        return {"Edit macro", {}, kFallback};
    const auto& b = macros.changedBefore;
    const auto& a = macros.changedAfter;
    const auto name = a.getProperty("name", {}).toString();
    if (b.getProperty("name", {}) != a.getProperty("name", {}))
        return {"Rename macro", name, kItem};
    if (b.getProperty("collapsed", {}) != a.getProperty("collapsed", {}))
        return {(bool)a.getProperty("collapsed", false) ? "Collapse macro" : "Expand macro", name, kValue};
    if (b.getProperty("colour", {}) != a.getProperty("colour", {}))
        return {"Change macro colour", name, kValue};
    if (!same(b.getProperty("members", {}), a.getProperty("members", {})))
        return {"Change macro members", name, kItem};
    if (!same(b.getProperty("ports", {}), a.getProperty("ports", {})))
        return {"Edit macro ports", name, kItem};
    if (!same(b.getProperty("bounds", {}), a.getProperty("bounds", {})))
        return {"Move macro", name, kMove};
    return {"Edit macro", name, kValue};
}

StepLabel forTransport(const synth::TransportDoc& before, const synth::TransportDoc& after) {
    if (before.bpm != after.bpm)
        return {"Change tempo", juce::String(after.bpm, 2).trimCharactersAtEnd("0").trimCharactersAtEnd(".") + " BPM",
                kValue};
    if (before.timeSigNumerator != after.timeSigNumerator || before.timeSigDenominator != after.timeSigDenominator)
        return {"Change time signature",
                juce::String(after.timeSigNumerator) + "/" + juce::String(after.timeSigDenominator), kValue};
    if (before.loopEnabled != after.loopEnabled)
        return {after.loopEnabled ? "Turn loop on" : "Turn loop off", {}, kValue};
    if (before.loopStartBeat != after.loopStartBeat || before.loopEndBeat != after.loopEndBeat)
        return {"Move loop", {}, kMove};
    if (before.punchEnabled != after.punchEnabled)
        return {after.punchEnabled ? "Turn punch on" : "Turn punch off", {}, kValue};
    if (before.punchStartBeat != after.punchStartBeat || before.punchEndBeat != after.punchEndBeat)
        return {"Move punch range", {}, kMove};
    if (!(before.songKey == after.songKey))
        return {"Change song key", {}, kValue};
    return {"Edit tempo changes", {}, kValue};
}

namespace {
juce::String liveName(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID id) {
    juce::DynamicObject::Ptr stub = new juce::DynamicObject();
    stub->setProperty("id", (int)id.uid);
    return nodeName(juce::var(stub.get()), &graph);
}
} // namespace

StepLabel forParameter(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node,
                       const juce::String& paramId) {
    juce::DynamicObject::Ptr stub = new juce::DynamicObject();
    stub->setProperty("id", (int)node.uid);
    const auto name = paramName(juce::var(stub.get()), paramId, &graph);
    if (name.equalsIgnoreCase("Muted")) // a channel's mute, named as its button says (channelSwitchLabel)
        if (auto* n = graph.getNodeForId(node); n != nullptr && n->getProcessor() != nullptr)
            for (auto* p : n->getProcessor()->getParameters())
                if (auto* withId = dynamic_cast<juce::AudioProcessorParameterWithID*>(p);
                    withId != nullptr && withId->paramID == paramId)
                    return {p->getValue() > 0.5f ? "Mute channel" : "Unmute channel", liveName(graph, node), kValue,
                            n->properties["uuid"].toString()};
    return {"Change " + name, liveName(graph, node), kValue};
}

StepLabel forPosition(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node) {
    return {"Move module", liveName(graph, node), kMove};
}

StepLabel forNodeState(juce::AudioProcessorGraph& graph, juce::AudioProcessorGraph::NodeID node) {
    return {"Edit module", liveName(graph, node), kValue};
}

StepLabel fixed(const juce::String& text, int weight) { return {text, {}, weight}; }

juce::String encode(const StepLabel& label, int id) {
    const juce::String sep = juce::String::charToString(kSeparator);
    return label.text + sep + label.detail + sep + juce::String(label.weight) + sep + juce::String(id);
}

bool decode(const juce::String& name, StepLabel& label, int& id) {
    juce::StringArray parts;
    parts.addTokens(name, juce::String::charToString(kSeparator), {});
    if (parts.size() != 4) {
        label = {name, {}, kNamed};
        id = 0;
        return false;
    }
    label = {parts[0], parts[1], parts[2].getIntValue()};
    id = parts[3].getIntValue();
    return true;
}

} // namespace undo_label
