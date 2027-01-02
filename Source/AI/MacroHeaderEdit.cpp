#include "AI/MacroHeaderEdit.h"

#include "AI/QuickControls.h"
#include "MacroFace.h"
#include "MacroSet.h"
#include "Modules/ModuleBase.h"
#include "UI/Macros/MacroCardComponent/MacroFaceGeometry.h"

#include <set>

namespace synth {

namespace {

using Graph = juce::AudioProcessorGraph;
using Header = MacroFaceHeader;

const juce::String kWhere = "\"macroHeader\": ";

template <typename Enum>
std::optional<Enum> wordIn(const juce::var& from, const char* key, const juce::StringArray& words) {
    const auto word = from.getProperty(key, {});
    const int index = word.isString() ? words.indexOf(word.toString()) : -1;
    return index >= 0 ? std::optional<Enum>((Enum)index) : std::nullopt;
}

// Anything else to do belongs to another card, so a plan that carries it is refused whole.
juce::String otherChangeIn(const juce::DynamicObject& root) {
    for (const auto& property : root.getProperties()) {
        const auto name = property.name.toString();
        if (name == MacroHeaderRequest::kKey || name == QuickControlsRequest::kKey || name == "suggestions")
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

const Macro* macroNamed(const MacroSet& macros, const juce::String& sound) {
    for (const auto& [id, name] : soundNamesOfMacros(macros))
        if (name.equalsIgnoreCase(sound))
            return macros.find(id);
    return nullptr;
}

// What a card with no face yet would be offered: its Macros cards' knobs come first on the suggested face.
bool holdsMacrosCard(const Graph& graph, const std::set<juce::String>& members) {
    for (const auto* node : graph.getNodes())
        if (const auto* module = dynamic_cast<const ModuleBase*>(node->getProcessor());
            module != nullptr && module->getModuleType() == ModuleType::MacroControl &&
            members.count(node->properties["uuid"].toString()) != 0)
            return true;
    return false;
}

// A sound that is not grouped yet gets a port for every cable that leaves it, so any such audio cable is an output.
bool sendsAudioOut(const Graph& graph, const std::set<juce::String>& members) {
    const auto inside = [&](Graph::NodeID id) {
        const auto* node = graph.getNodeForId(id);
        return node != nullptr && members.count(node->properties["uuid"].toString()) != 0;
    };
    for (const auto& cable : graph.getConnections())
        if (cable.source.channelIndex != Graph::midiChannelIndex && inside(cable.source.nodeID) &&
            !inside(cable.destination.nodeID))
            return true;
    return false;
}

juce::String sentenceCase(const juce::String& word) { return word.substring(0, 1).toUpperCase() + word.substring(1); }

void addRows(const Header& from, ResolvedMacroHeader& out) {
    const auto on = "on " + out.sound;
    const auto& to = out.header;
    if (to.icon != from.icon)
        out.rows.emplace_back(to.icon == Header::Icon::None ? juce::String("No icon")
                                                            : sentenceCase(Header::iconWords()[(int)to.icon]) + " icon",
                              on);
    if (to.title != from.title)
        out.rows.emplace_back(sentenceCase(Header::titleWords()[(int)to.title]) + " title", on);
    if (to.between != from.between)
        out.rows.emplace_back(to.between == Header::Between::Knobs  ? "My knobs between the ports"
                              : to.between == Header::Between::Wave ? "Live wave between the ports"
                                                                    : "Nothing between the ports",
                              on);
}

} // namespace

bool MacroHeaderRequest::isIn(const juce::var& root) {
    const auto* object = root.getDynamicObject();
    return object != nullptr && object->hasProperty(kKey);
}

juce::String readMacroHeader(const juce::var& root, MacroHeaderRequest& out) {
    out = {};
    const auto* plan = root.getDynamicObject();
    const auto value = root.getProperty(MacroHeaderRequest::kKey, {});
    if (plan == nullptr || value.getDynamicObject() == nullptr)
        return kWhere + "it must be an object {sound, icon?, title?, between?}.";
    if (const auto other = otherChangeIn(*plan); other.isNotEmpty())
        return kWhere + "it must be the only change of the plan, but " + other + ".";
    const auto sound = value.getProperty("sound", {});
    if (!sound.isString() || sound.toString().trim().isEmpty() || sound.toString().length() > ProjectSound::kMaxName)
        return kWhere + "it needs \"sound\", the custom module's name.";
    out.sound = sound.toString().trim();
    out.icon = wordIn<Header::Icon>(value, "icon", Header::iconWords());
    out.title = wordIn<Header::Title>(value, "title", Header::titleWords());
    out.between = wordIn<Header::Between>(value, "between", Header::betweenWords());
    return {};
}

juce::String resolveMacroHeader(const MacroHeaderRequest& request, const Graph& graph, const MacroSet& macros,
                                const ResolvedQuickControls* knobs, ResolvedMacroHeader& out) {
    out = {};
    const Macro* macro = nullptr;
    if (knobs != nullptr) {
        if (!knobs->sound.equalsIgnoreCase(request.sound))
            return kWhere + "it names another sound than \"quickControls\" does.";
        out.sound = knobs->sound;
        macro = macros.find(knobs->macroId);
        out.memberUuids = knobs->memberUuids;
    } else {
        macro = macroNamed(macros, request.sound);
        if (macro == nullptr)
            return kWhere + "\"" + request.sound + "\" is not a custom module of this project.";
        out.sound = soundNamesOfMacros(macros).at(macro->id);
    }

    std::optional<MacroFace> face;
    if (knobs != nullptr)
        face = knobs->face;
    else if (macro->face)
        face = *macro->face;
    std::set<juce::String> members(out.memberUuids.begin(), out.memberUuids.end());
    if (macro != nullptr) {
        out.macroId = macro->id;
        out.folded = macro->collapsed || knobs != nullptr; // knobs fold it
        members = macros.descendantMembers(macro->id);
    }

    const auto before = macro != nullptr && macro->face ? macro->face->header : Header();
    out.header = before;
    out.header.icon = request.icon.value_or(before.icon);
    out.header.title = request.title.value_or(before.title);
    out.header.between = request.between.value_or(before.between);

    if (request.between == Header::Between::Knobs &&
        !(face ? macro_face::hasOwnKnob(*face) : holdsMacrosCard(graph, members)))
        return kWhere + macro_face::kNoKnobReason + ".";
    if (request.between == Header::Between::Wave &&
        !(macro != nullptr ? macro_face::firstAudioOutput(*macro) != nullptr : sendsAudioOut(graph, members)))
        return kWhere + macro_face::kNoWaveReason + ".";
    addRows(before, out);
    return {};
}

juce::String describeMacroHeader(const ResolvedMacroHeader& resolved) {
    if (resolved.rows.empty())
        return resolved.sound + " already has that header.";
    auto text = "Changes the header of " + resolved.sound + ". The sound stays the same.";
    if (!resolved.folded)
        text << " The header shows when the module is folded.";
    return text;
}

} // namespace synth
