#include "AI/QuickControls.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/MacroHeaderEdit.h"
#include "AI/PartNames.h"
#include "AI/ProjectSounds.h"
#include "MacroSet.h"
#include "Modules/ModuleBase.h"
#include <algorithm>
#include <cmath>
#include <set>

namespace synth {

namespace {

using Graph = juce::AudioProcessorGraph;

const juce::String kWhere = "\"quickControls\": ";
constexpr const char* kSectionId = "quick-controls";
constexpr const char* kSectionTitle = "Quick controls";

juce::String unknownKey(const juce::DynamicObject& object, std::initializer_list<const char*> allowed) {
    for (const auto& property : object.getProperties()) {
        const auto name = property.name.toString();
        if (std::none_of(allowed.begin(), allowed.end(), [&](const char* key) { return name == key; }))
            return name;
    }
    return {};
}

bool isNumber(const juce::var& value) { return value.isInt() || value.isInt64() || value.isDouble(); }

bool readId(const juce::var& value, juce::uint32& out) {
    if (!isNumber(value))
        return false;
    const double number = (double)value;
    if (!(number >= 0 && number <= 4294967295.0) || number != std::floor(number))
        return false;
    out = (juce::uint32)(juce::int64)number;
    return true;
}

// Absent is fine; present must be a string that is not blank and within `max`.
juce::String readText(const juce::DynamicObject& object, const char* key, int max, juce::String& out) {
    if (!object.hasProperty(key))
        return {};
    const auto& value = object.getProperty(key);
    if (!value.isString() || value.toString().trim().isEmpty())
        return kWhere + "\"" + key + "\" must be a non-empty string.";
    if (value.toString().length() > max)
        return kWhere + "\"" + key + "\" is longer than " + juce::String(max) + " letters.";
    out = value.toString().trim();
    return {};
}

// The card promises that nothing in the sound changes, so a plan that carries anything else to do is refused whole.
juce::String otherChangeIn(const juce::DynamicObject& root) {
    for (const auto& property : root.getProperties()) {
        const auto name = property.name.toString();
        // A header for the same card may come along; MacroHeaderEdit checks it is the same one.
        if (name == QuickControlsRequest::kKey || name == MacroHeaderRequest::kKey || name == "suggestions")
            continue;
        const auto& value = property.value;
        if (name == "mode") {
            if (value.toString() != "merge")
                return "\"mode\" is not \"merge\"";
            continue;
        }
        const auto* list = value.getArray();
        const auto* object = value.getDynamicObject();
        if ((list != nullptr && !list->isEmpty()) || (object != nullptr && object->getProperties().size() > 0) ||
            (value.isBool() && (bool)value))
            return "\"" + name + "\" is filled in";
    }
    return {};
}

juce::String readMembers(const juce::DynamicObject& object, QuickControlsRequest& out) {
    const auto* members = object.getProperty("members").getArray();
    if (members == nullptr || members->isEmpty())
        return kWhere + "it needs \"members\", every node id of the sound.";
    if (members->size() > ProjectSound::kMaxNodes)
        return kWhere + "\"members\" lists more than " + juce::String(ProjectSound::kMaxNodes) + " nodes.";
    for (const auto& member : *members) {
        juce::uint32 id = 0;
        if (!readId(member, id))
            return kWhere + "\"members\" must hold integer node ids.";
        if (std::find(out.members.begin(), out.members.end(), id) != out.members.end())
            return kWhere + "\"members\" lists node " + juce::String(id) + " twice.";
        out.members.push_back(id);
    }
    return {};
}

juce::String readControl(const juce::var& value, QuickControlsRequest& out) {
    const auto* object = value.getDynamicObject();
    if (object == nullptr)
        return kWhere + "each control must be an object {node, param, label?, asked?}.";
    if (const auto stranger = unknownKey(*object, {"node", "param", "label", "asked"}); stranger.isNotEmpty())
        return kWhere + "a control has an unknown field \"" + stranger + "\".";
    QuickControlsRequest::Control control;
    if (!readId(object->getProperty("node"), control.node))
        return kWhere + "a control needs \"node\", a node id.";
    if (std::find(out.members.begin(), out.members.end(), control.node) == out.members.end())
        return kWhere + "a control names node " + juce::String(control.node) + ", which is not one of \"members\".";
    if (!object->getProperty("param").isString() || object->getProperty("param").toString().isEmpty())
        return kWhere + "a control needs \"param\", a parameter id.";
    control.param = object->getProperty("param").toString();
    juce::String label;
    if (const auto error = readText(*object, "label", MacroFace::kMaxTextLength, label); error.isNotEmpty())
        return error;
    if (label.isNotEmpty())
        control.label = label;
    if (object->hasProperty("asked")) {
        if (!object->getProperty("asked").isBool())
            return kWhere + "\"asked\" must be true or false.";
        control.asked = (bool)object->getProperty("asked");
    }
    if (std::any_of(out.controls.begin(), out.controls.end(), [&control](const auto& other) {
            return other.node == control.node && other.param == control.param;
        }))
        return kWhere + "\"" + control.param + "\" of node " + juce::String(control.node) + " is listed twice.";
    out.controls.push_back(std::move(control));
    return {};
}

juce::String readCount(const juce::DynamicObject& object, QuickControlsRequest& out) {
    if (!object.hasProperty("count"))
        return {};
    juce::uint32 count = 0;
    if (!readId(object.getProperty("count"), count) || count < 1 ||
        count > (juce::uint32)QuickControlsRequest::kMaxControls)
        return kWhere + "\"count\" must be a whole number from 1 to " +
               juce::String(QuickControlsRequest::kMaxControls) + ".";
    out.count = (int)count;
    return {};
}

} // namespace

bool QuickControlsRequest::isIn(const juce::var& root) {
    const auto* object = root.getDynamicObject();
    return object != nullptr && object->hasProperty(kKey);
}

juce::String readQuickControls(const juce::var& root, QuickControlsRequest& out) {
    out = {};
    const auto* plan = root.getDynamicObject();
    const auto* object = root.getProperty(QuickControlsRequest::kKey, {}).getDynamicObject();
    if (plan == nullptr || object == nullptr)
        return kWhere + "it must be an object {sound, members, controls, count?, note?}.";
    if (const auto other = otherChangeIn(*plan); other.isNotEmpty())
        return kWhere + "it must be the only change of the plan, but " + other + ".";
    if (const auto stranger = unknownKey(*object, {"sound", "members", "controls", "count", "note"});
        stranger.isNotEmpty())
        return kWhere + "it has an unknown field \"" + stranger + "\".";
    if (!object->hasProperty("sound"))
        return kWhere + "it needs \"sound\", the sound's name.";
    if (const auto error = readText(*object, "sound", ProjectSound::kMaxName, out.sound); error.isNotEmpty())
        return error;
    if (const auto error = readMembers(*object, out); error.isNotEmpty())
        return error;
    const auto* controls = object->getProperty("controls").getArray();
    if (controls == nullptr || controls->isEmpty())
        return kWhere + "it needs \"controls\", at least one {node, param}.";
    if (controls->size() > QuickControlsRequest::kMaxControls)
        return kWhere + "it lists more than " + juce::String(QuickControlsRequest::kMaxControls) + " controls.";
    for (const auto& control : *controls)
        if (const auto error = readControl(control, out); error.isNotEmpty())
            return error;
    if (const auto error = readCount(*object, out); error.isNotEmpty())
        return error;
    return readText(*object, "note", QuickControlsRequest::kMaxNote, out.note);
}

namespace {

// The sound `members` are, by the same functions that listed it in the request, so a set of ids that is only part of a
// sound, spans two or is out of date names nothing.
juce::String findSound(const QuickControlsRequest& request, const Graph& graph, const MacroSet& macros,
                       ResolvedQuickControls& out) {
    const std::set<juce::uint32> wanted(request.members.begin(), request.members.end());
    const auto names = soundNamesOfMacros(macros);
    bool sameModules = false;
    for (const auto& macro : macros.getAll()) {
        const auto nodes = soundNodesOfMacro(graph, macros, macro.id);
        if (std::set<juce::uint32>(nodes.begin(), nodes.end()) != wanted)
            continue;
        sameModules = true;
        if (names.at(macro.id) == request.sound) {
            out.macroId = macro.id;
            return {};
        }
    }
    if (sameModules)
        return kWhere + "\"" + request.sound + "\" is not the name of the sound these nodes are.";
    if (std::any_of(names.begin(), names.end(), [&](const auto& entry) { return entry.second == request.sound; }))
        return kWhere + "\"members\" are not the nodes of \"" + request.sound + "\".";
    const auto together = looseSoundAround(graph, macros, request.members.front());
    for (const auto id : request.members)
        if (std::find(together.begin(), together.end(), id) == together.end())
            return kWhere + "\"members\" are not one sound of this project: node " + juce::String(id) +
                   " does not belong with the others.";
    return {};
}

const juce::RangedAudioParameter* findParameter(const ModuleBase& module, const juce::String& id) {
    for (auto* parameter : module.getParameters())
        if (const auto* ranged = dynamic_cast<const juce::RangedAudioParameter*>(parameter);
            ranged != nullptr && ranged->paramID == id)
            return ranged;
    return nullptr;
}

using Shown = std::set<std::pair<juce::String, juce::String>>; // (node uuid, parameter id)

Shown shownOn(const MacroFace& face) {
    Shown shown;
    for (const auto& section : face.layout.sections)
        for (const auto& item : section.items)
            if (const auto* param = std::get_if<CardParamItem>(&item); param != nullptr && param->node) {
                shown.insert({*param->node, param->paramId});
                if (param->yParamId)
                    shown.insert({*param->node, *param->yParamId});
            }
    return shown;
}

// Every module's name as the cards number them: "Filter", or "Filter 2" where there are several.
juce::String nameOfModule(const Graph& graph, const Graph::Node& wanted) {
    std::vector<std::pair<juce::String, juce::String>> all;
    juce::String name;
    for (const auto* node : graph.getNodes()) {
        const auto title = node->properties["displayName"].toString();
        all.emplace_back(node->properties["uuid"].toString(),
                         title.isNotEmpty() ? title : AIStateMapper::getFactoryTypeName(node->getProcessor()));
        if (node == &wanted)
            name = all.back().second;
    }
    const auto uuid = wanted.properties["uuid"].toString();
    const auto numbered = partnames::numbered(all, {uuid});
    const auto found = numbered.find(uuid);
    return found != numbered.end() ? found->second : name;
}

juce::String addControl(const QuickControlsRequest::Control& control, const Graph& graph, Shown& shown,
                        CardSection& section, ResolvedQuickControls& out) {
    const auto* node = graph.getNodeForId(Graph::NodeID(control.node));
    const auto* module = node != nullptr ? dynamic_cast<const ModuleBase*>(node->getProcessor()) : nullptr;
    if (module == nullptr)
        return kWhere + "node " + juce::String(control.node) + " is not in this project.";
    if (module->getModuleType() == ModuleType::HostedPlugin)
        return kWhere + "node " + juce::String(control.node) +
               " is a plug-in, and the controls of a plug-in cannot be put on the front of a card.";
    const auto* param = findParameter(*module, control.param);
    if (param == nullptr || !module->isParameterExposed(control.param) || !macroFaceDraws(*module, *param))
        return kWhere + "\"" + control.param + "\" is not a control of node " + juce::String(control.node) +
               " that a card can show.";
    const auto uuid = node->properties["uuid"].toString();
    if (!shown.insert({uuid, control.param}).second)
        return {}; // already on the front, where it stays
    CardParamItem item;
    item.paramId = control.param;
    item.node = uuid;
    item.label = control.label;
    section.items.emplace_back(std::move(item));

    const auto own = param->getName(MacroFace::kMaxTextLength);
    const auto source = "from " + nameOfModule(graph, *node);
    const bool renamed = control.label && !control.label->equalsIgnoreCase(own);
    out.rows.push_back({control.label.value_or(own), renamed ? source + ", its " + own : source});
    return {};
}

int columnsFor(size_t controls) { return controls == 4 || controls > 6 ? 4 : CardSection::kDefaultColumns; }

// The new knobs go under everything the front has. An earlier quick row takes more only while it is still the last
// section and laid out by the app: one the user rearranged is theirs.
void addToFace(MacroFace& face, CardSection added) {
    auto& sections = face.layout.sections;
    if (!sections.empty()) {
        auto& last = sections.back();
        const bool placedByHand = std::any_of(last.items.begin(), last.items.end(), [](const CardItem& item) {
            const auto* param = std::get_if<CardParamItem>(&item);
            return param == nullptr || param->at.has_value();
        });
        if (last.id.startsWith(kSectionId) && last.presentation == CardPresentation::Grid && !placedByHand) {
            for (auto& item : added.items)
                last.items.push_back(std::move(item));
            return;
        }
    }
    const auto taken = [&sections](const juce::String& id) {
        return std::any_of(sections.begin(), sections.end(), [&id](const auto& section) { return section.id == id; });
    };
    added.id = kSectionId;
    for (int n = 2; taken(added.id); ++n)
        added.id = juce::String(kSectionId) + "-" + juce::String(n);
    added.title = juce::String(kSectionTitle);
    added.columns = columnsFor(added.items.size());
    sections.push_back(std::move(added));
}

juce::String numberWord(size_t number) {
    static const char* const words[] = {"no", "one", "two", "three", "four", "five", "six", "seven", "eight"};
    return number < std::size(words) ? juce::String(words[number]) : juce::String((int)number);
}

} // namespace

juce::String resolveQuickControls(const QuickControlsRequest& request, Graph& graph, const MacroSet& macros,
                                  ResolvedQuickControls& out) {
    out = {};
    out.sound = request.sound;
    for (const auto id : request.members) {
        auto* node = graph.getNodeForId(Graph::NodeID(id));
        if (node == nullptr)
            return kWhere + "node " + juce::String(id) + " is not in this project.";
        AIStateMapper::ensureNodeUuid(node);
    }
    if (const auto error = findSound(request, graph, macros, out); error.isNotEmpty())
        return error;
    const std::set<juce::uint32> members(request.members.begin(), request.members.end());
    std::set<juce::String> faceNodes;
    for (const auto* node : graph.getNodes())
        if (members.count(node->nodeID.uid) != 0) {
            out.memberUuids.push_back(node->properties["uuid"].toString());
            faceNodes.insert(out.memberUuids.back());
        }

    const auto* macro = macros.find(out.macroId);
    if (macro != nullptr && macro->face)
        out.face = *macro->face;
    out.face.layout.version = CardLayout::kCurrentVersion;
    auto shown = shownOn(out.face);
    CardSection added;
    for (const auto& control : request.controls)
        if (const auto error = addControl(control, graph, shown, added, out); error.isNotEmpty())
            return error;
    if (!added.items.empty())
        addToFace(out.face, std::move(added));
    if (const auto reason = validateMacroFace(out.face, faceNodes, macroFaceParamsInGraph(graph)); reason.isNotEmpty())
        return kWhere + "the front was refused: " + reason + ".";
    out.userNamedThem =
        std::all_of(request.controls.begin(), request.controls.end(), [](const auto& c) { return c.asked; });
    if ((int)out.rows.size() < request.count.value_or(QuickControlsRequest::kDefaultCount))
        out.note = request.note;
    return {};
}

juce::String describeQuickControls(const ResolvedQuickControls& resolved) {
    if (resolved.rows.empty())
        return "These controls are already on the front of " + resolved.sound + ".";
    const auto count = (int)resolved.rows.size();
    auto text =
        "Puts " + juce::String(count) + (count == 1 ? " knob" : " knobs") + " on the front of " + resolved.sound + ". ";
    if (resolved.note.isNotEmpty())
        text << resolved.note << (resolved.note.getLastCharacters(1).containsAnyOf(".!?") ? " " : ". ");
    return text + "The sound stays the same.";
}

juce::String introduceQuickControls(const ResolvedQuickControls& resolved) {
    if (resolved.rows.empty())
        return {};
    if (resolved.userNamedThem)
        return resolved.rows.size() == 1 ? "Here is the control you asked for."
                                         : "Here are the controls you asked for.";
    if (resolved.rows.size() == 1)
        return "I picked the control that shapes " + resolved.sound + " the most.";
    return "I picked the " + numberWord(resolved.rows.size()) + " controls that shape " + resolved.sound + " the most.";
}

} // namespace synth
