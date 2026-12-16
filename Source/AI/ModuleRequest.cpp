#include "AI/ModuleRequest.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Mixer/MasterSplice.h"
#include <algorithm>
#include <cmath>

namespace synth {

int ModuleRequest::controlCount() const {
    int count = 0;
    for (const auto& row : rows)
        count += (int)row.controls.size();
    return count;
}

namespace {

// The widgets a model may name: the plain controls a face draws for any parameter kind. Pads, buttons and the Sync
// pill need a second parameter or a paired control, so they stay the layout editor's.
const std::map<juce::String, CardWidget>& authorableWidgets() {
    static const std::map<juce::String, CardWidget> widgets{
        {"auto", CardWidget::Auto},     {"knob", CardWidget::Knob},     {"knobLarge", CardWidget::KnobLarge},
        {"faderV", CardWidget::FaderV}, {"faderH", CardWidget::FaderH}, {"toggle", CardWidget::Toggle},
        {"choice", CardWidget::Choice}};
    return widgets;
}

// Every key of `object` is one of `allowed`; else the first stranger. A closed object, as a timeline op is: a field
// the gate never looked at cannot ride through it.
juce::String unknownKey(const juce::DynamicObject& object, std::initializer_list<const char*> allowed) {
    for (const auto& property : object.getProperties()) {
        const auto name = property.name.toString();
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char* key) { return name == key; }))
            return name;
    }
    return {};
}

bool readId(const juce::var& value, juce::uint32& out) {
    if (!(value.isInt() || value.isInt64() || value.isDouble()))
        return false;
    const double number = (double)value;
    if (number < 0 || number > 4294967295.0 || number != std::floor(number))
        return false;
    out = (juce::uint32)(juce::int64)number;
    return true;
}

// An optional short text: absent is fine, present must be a non-empty string within the face's text bound.
juce::String readText(const juce::DynamicObject& object, const char* key, const juce::String& what,
                      std::optional<juce::String>& out) {
    if (!object.hasProperty(key))
        return {};
    const auto& value = object.getProperty(key);
    if (!value.isString() || value.toString().trim().isEmpty())
        return "\"module\": " + what + " must be a non-empty string.";
    if (value.toString().length() > MacroFace::kMaxTextLength)
        return "\"module\": " + what + " is longer than " + juce::String(MacroFace::kMaxTextLength) + " characters.";
    out = value.toString().trim();
    return {};
}

juce::String readMembers(const juce::DynamicObject& object, const std::set<juce::uint32>& patchNodeIds,
                         ModuleRequest& out) {
    const auto* members = object.getProperty("members").getArray();
    if (members == nullptr)
        return "\"module\" needs a \"members\" array of the patch node ids to group.";
    if (members->size() < ModuleRequest::kMinMembers)
        return "\"module\".members needs at least " + juce::String(ModuleRequest::kMinMembers) +
               " node ids: a custom module groups several modules.";
    if (members->size() > ModuleRequest::kMaxMembers)
        return "\"module\".members lists more than " + juce::String(ModuleRequest::kMaxMembers) + " modules.";
    for (const auto& member : *members) {
        juce::uint32 id = 0;
        if (!readId(member, id))
            return "\"module\".members must hold integer node ids.";
        if (patchNodeIds.count(id) == 0)
            return "\"module\".members names node " + juce::String(id) +
                   ", which this patch does not create: list only ids from this patch's \"nodes\".";
        if (std::find(out.members.begin(), out.members.end(), id) != out.members.end())
            return "\"module\".members lists node " + juce::String(id) + " twice.";
        out.members.push_back(id);
    }
    return {};
}

juce::String readControl(const juce::var& value, ModuleRequest& request, ModuleRequest::Control& out) {
    auto* object = value.getDynamicObject();
    if (object == nullptr)
        return "\"module\": each face item must be an object {node, param, widget?, label?}.";
    if (const auto stranger = unknownKey(*object, {"node", "param", "widget", "label"}); stranger.isNotEmpty())
        return "\"module\": a face item has an unknown field \"" + stranger + "\".";
    if (!readId(object->getProperty("node"), out.node))
        return "\"module\": a face item needs \"node\", a patch node id.";
    if (std::find(request.members.begin(), request.members.end(), out.node) == request.members.end())
        return "\"module\": a face item names node " + juce::String(out.node) + ", which is not one of its members.";
    const auto& param = object->getProperty("param");
    if (!param.isString() || param.toString().isEmpty())
        return "\"module\": a face item needs \"param\", the parameter id it controls.";
    out.param = param.toString();
    if (object->hasProperty("widget")) {
        const auto found = authorableWidgets().find(object->getProperty("widget").toString());
        if (found == authorableWidgets().end())
            return "\"module\": a face item's \"widget\" must be one of auto, knob, knobLarge, faderV, faderH, "
                   "toggle, choice.";
        out.widget = found->second;
    }
    return readText(*object, "label", "a face item's \"label\"", out.label);
}

juce::String readFace(const juce::var& value, ModuleRequest& out) {
    auto* face = value.getDynamicObject();
    if (face == nullptr)
        return "\"module\" needs a \"face\" object {width?, rows}.";
    if (const auto stranger = unknownKey(*face, {"width", "rows"}); stranger.isNotEmpty())
        return "\"module\".face has an unknown field \"" + stranger + "\": it takes only width and rows.";
    if (face->hasProperty("width")) {
        const auto& width = face->getProperty("width");
        if (!(width.isInt() || width.isInt64() || width.isDouble()) || !MacroFace::isWidthStep((double)width))
            return "\"module\".face.width must be 1, 1.5, 2 or 2.5.";
        out.width = (double)width;
    }
    const auto* rows = face->getProperty("rows").getArray();
    if (rows == nullptr || rows->isEmpty())
        return "\"module\".face needs \"rows\", a non-empty array of {title?, items}.";
    if (rows->size() > MacroFace::kMaxSections)
        return "\"module\".face has more than " + juce::String(MacroFace::kMaxSections) + " rows.";
    int total = 0;
    for (const auto& rowVar : *rows) {
        auto* row = rowVar.getDynamicObject();
        if (row == nullptr)
            return "\"module\".face.rows must hold objects {title?, items}.";
        if (const auto stranger = unknownKey(*row, {"title", "items"}); stranger.isNotEmpty())
            return "\"module\": a face row has an unknown field \"" + stranger + "\".";
        ModuleRequest::Row parsed;
        if (const auto error = readText(*row, "title", "a row's \"title\"", parsed.title); error.isNotEmpty())
            return error;
        const auto* items = row->getProperty("items").getArray();
        if (items == nullptr || items->isEmpty())
            return "\"module\": every face row needs a non-empty \"items\" array.";
        total += items->size();
        if (total > MacroFace::kMaxItems)
            return "\"module\".face has more than " + juce::String(MacroFace::kMaxItems) + " controls.";
        for (const auto& item : *items) {
            ModuleRequest::Control control;
            if (const auto error = readControl(item, out, control); error.isNotEmpty())
                return error;
            parsed.controls.push_back(std::move(control));
        }
        out.rows.push_back(std::move(parsed));
    }
    return {};
}

} // namespace

// The model asks; the app builds. Shape only here: what the members are and what each control names is checked
// again once the patch has made real nodes (resolveModuleRequest), the same two steps as a face read from a file.
juce::String readModuleRequest(const juce::var& value, const std::set<juce::uint32>& patchNodeIds, ModuleRequest& out) {
    out = {};
    auto* object = value.getDynamicObject();
    if (object == nullptr)
        return "\"module\" must be an object {name, members, face}.";
    if (const auto stranger = unknownKey(*object, {"name", "members", "face"}); stranger.isNotEmpty())
        return "\"module\" has an unknown field \"" + stranger + "\": it takes only name, members and face.";
    std::optional<juce::String> name;
    if (!object->hasProperty("name"))
        return "\"module\" needs a \"name\".";
    if (const auto error = readText(*object, "name", "\"name\"", name); error.isNotEmpty())
        return error;
    out.name = *name;
    if (const auto error = readMembers(*object, patchNodeIds, out); error.isNotEmpty())
        return error;
    return readFace(object->getProperty("face"), out);
}

juce::String readPlanModule(const juce::var& root, const std::set<juce::uint32>& patchNodeIds,
                            std::optional<ModuleRequest>& out) {
    out.reset();
    auto* rootObj = root.getDynamicObject();
    if (rootObj == nullptr || !rootObj->hasProperty(ModuleRequest::kKey))
        return {};
    return readModuleRequest(rootObj->getProperty(ModuleRequest::kKey), patchNodeIds, out.emplace());
}

namespace {

// One grid section per row, ids the app picks: the card lays the controls out, so no item carries a position.
MacroFace buildFace(const ModuleRequest& request, const std::map<juce::uint32, juce::String>& uuidOf) {
    MacroFace face;
    face.widthStep = request.width;
    for (size_t r = 0; r < request.rows.size(); ++r) {
        CardSection section;
        section.id = "row-" + juce::String((int)r + 1);
        section.title = request.rows[r].title;
        for (const auto& control : request.rows[r].controls) {
            CardParamItem item;
            item.paramId = control.param;
            item.node = uuidOf.at(control.node);
            item.widget = control.widget;
            item.label = control.label;
            section.items.emplace_back(std::move(item));
        }
        face.layout.sections.push_back(std::move(section));
    }
    return face;
}

} // namespace

// "Created by this patch" is read off the graph, not the JSON: an id that is also a live node's uid is an edit in a
// merge, and only the run knows which nodes it made. The face then passes the same gate a face from a file does.
juce::String resolveModuleRequest(const ModuleRequest& request, juce::AudioProcessorGraph& graph,
                                  const std::map<int, juce::AudioProcessorGraph::NodeID>& idMap,
                                  const std::set<juce::AudioProcessorGraph::NodeID>& nodesBefore, ResolvedModule& out) {
    out = {};
    std::map<juce::uint32, juce::String> uuidOf;
    std::set<juce::String> faceNodes;
    for (const auto id : request.members) {
        const auto mapped = idMap.find((int)id);
        auto* node = mapped != idMap.end() ? graph.getNodeForId(mapped->second) : nullptr;
        if (node == nullptr || nodesBefore.count(node->nodeID) > 0)
            return "\"module\".members names node " + juce::String(id) +
                   ", which this patch does not create: a custom module groups only new modules.";
        if (isOutputDockProcessor(node->getProcessor()))
            return "\"module\".members names node " + juce::String(id) +
                   ", an output module, which never joins a custom module.";
        const auto uuid = AIStateMapper::ensureNodeUuid(node);
        uuidOf[id] = uuid;
        faceNodes.insert(uuid);
        out.members.push_back(node->nodeID);
        out.memberUuids.push_back(uuid);
    }
    out.face = buildFace(request, uuidOf);
    if (const auto reason = validateMacroFace(out.face, faceNodes, macroFaceParamsInGraph(graph)); reason.isNotEmpty())
        return "\"module\".face was refused: " + reason + ".";
    out.name = request.name;
    out.controlCount = request.controlCount();
    return {};
}

juce::String describeModule(const ResolvedModule& module) {
    const int members = (int)module.members.size();
    return "Adds a custom module \"" + module.name + "\" with " + juce::String(members) +
           (members == 1 ? " module and " : " modules and ") + juce::String(module.controlCount) +
           (module.controlCount == 1 ? " control" : " controls") + " on its face";
}

} // namespace synth
