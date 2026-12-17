// Concern: the size of what the read tools answer. The full module catalog and a very large patch are both over what
// an agent's client takes in one tool result, so each has a short form and an argument that asks for detail. The hosted
// chat's own catalog (AIStateMapper::getModuleCatalogJson) is read here, never changed.

#include "AI/Mcp/McpToolReplies.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/ModuleBase.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"

namespace synth::mcp {

namespace {

// "0 Audio, 2 Cutoff": the raw channel a connection names, once per jack the card draws.
juce::String portList(juce::AudioProcessor& processor, bool input) {
    const int channels = input ? processor.getTotalNumInputChannels() : processor.getTotalNumOutputChannels();
    auto* module = dynamic_cast<ModuleBase*>(&processor);
    juce::StringArray ports;
    for (int ch = 0; ch < channels; ++ch) {
        if (module == nullptr) {
            ports.add(juce::String(ch));
            continue;
        }
        const auto port = input ? module->mapInputChannel(ch) : module->mapOutputChannel(ch);
        const int jacks = input ? module->getVisibleInputPortCount() : module->getVisibleOutputPortCount();
        if (!port.isPolyGroupHead || port.visibleJackIndex >= jacks)
            continue;
        ports.add(juce::String(ch) + " " +
                  (input ? module->getInputPortLabel(port.visibleJackIndex)
                         : module->getOutputPortLabel(port.visibleJackIndex)));
    }
    return ports.isEmpty() ? juce::String("none") : ports.joinIntoString(", ");
}

juce::String catalogLine(const juce::String& name, const juce::var& entry) {
    auto line = name;
    const auto category = entry.getProperty("category", {}).toString();
    if (category.isNotEmpty())
        line << " [" << category << "]";
    // The library's description, first sentence only; its stand-in for an undescribed module says nothing.
    const auto purpose = ModuleLibraryComponent::descriptionFor(name);
    if (purpose != "Audio processing module.")
        line << ": " << purpose.upToFirstOccurrenceOf(". ", false, false).trimCharactersAtEnd(".") << ".";
    if (auto processor = AIStateMapper::createModule(name))
        line << " In: " << portList(*processor, true) << ". Out: " << portList(*processor, false) << ".";
    line << " Params: " << entry.getProperty("params", {}).size() << ".";
    return line;
}

} // namespace

McpToolResult withinLimit(McpToolResult result) {
    if (result.text.length() <= kMaxToolResultChars)
        return result;
    return {true, "That answer is " + juce::String(result.text.length()) + " characters, over the limit of " +
                      juce::String(kMaxToolResultChars) + ". Ask for less at a time (fewer `types` or `ids`)."};
}

McpToolResult moduleCatalog(const juce::var& types) {
    auto wanted = types;
    if (wanted.isString() && !isNestedTooDeeply(wanted.toString()))
        wanted = juce::JSON::parse(wanted.toString());
    if (!types.isVoid() && wanted.getArray() == nullptr)
        return {true, "`types` must be an array of module type names."};

    const auto catalog = juce::JSON::parse(AIStateMapper::getModuleCatalogJson());
    const auto moduleList = catalog.getProperty("modules", {});
    const auto* modules = moduleList.getDynamicObject();
    if (modules == nullptr)
        return {true, "the module catalog could not be read"};

    if (wanted.getArray() == nullptr || wanted.getArray()->isEmpty()) {
        juce::StringArray lines;
        lines.add("Module types a patch may use. In/Out list the port numbers for a connection's dstPort/srcPort "
                  "(as the module is added, Poly off); MIDI cables use -1 for both. To modulate a knob, use "
                  "`modulations` with `destParam`. For parameter ids, ranges and choices, call get_module_catalog "
                  "with `types`.");
        for (const auto& module : modules->getProperties())
            lines.add(catalogLine(module.name.toString(), module.value));
        return {false, lines.joinIntoString("\n")};
    }

    juce::DynamicObject::Ptr found = new juce::DynamicObject();
    juce::StringArray unknown, known;
    for (const auto& module : modules->getProperties())
        known.add(module.name.toString());
    for (const auto& type : *wanted.getArray()) {
        const auto name = type.toString();
        if (known.contains(name))
            found->setProperty(juce::Identifier(name), moduleList[juce::Identifier(name)]);
        else
            unknown.add("\"" + name + "\"");
    }
    if (!unknown.isEmpty())
        return {true, "No such module type: " + unknown.joinIntoString(", ") +
                          ". The types are: " + known.joinIntoString(", ") + "."};
    juce::DynamicObject::Ptr out = new juce::DynamicObject();
    out->setProperty("modules", juce::var(found.get()));
    return {false, juce::JSON::toString(juce::var(out.get()), true)};
}

juce::String patchText(const juce::String& patchJson, const juce::var& ids) {
    const auto* wanted = ids.getArray();
    const bool filtered = wanted != nullptr && !wanted->isEmpty();
    if (!filtered && patchJson.length() <= kMaxToolResultChars)
        return patchJson;

    auto patch = juce::JSON::parse(patchJson);
    const auto isWanted = [wanted](const juce::var& id) {
        for (const auto& w : *wanted)
            if (static_cast<int>(w) == static_cast<int>(id))
                return true;
        return false;
    };
    if (filtered) {
        if (auto* nodes = patch.getProperty("nodes", {}).getArray())
            nodes->removeIf([&](const juce::var& node) { return !isWanted(node["id"]); });
        if (auto* cables = patch.getProperty("connections", {}).getArray())
            cables->removeIf([&](const juce::var& c) { return !isWanted(c["src"]) && !isWanted(c["dst"]); });
        return juce::JSON::toString(patch, true);
    }

    auto text = juce::JSON::toString(patch, true);
    if (text.length() <= kMaxToolResultChars)
        return text;
    if (auto* nodes = patch.getProperty("nodes", {}).getArray())
        for (auto& node : *nodes)
            if (auto* object = node.getDynamicObject()) {
                object->removeProperty("params");
                object->removeProperty("state");
            }
    if (auto* object = patch.getDynamicObject())
        object->setProperty("note", "Too large to show with parameters: call get_patch with `ids` for the modules "
                                    "you need.");
    return juce::JSON::toString(patch, true);
}

} // namespace synth::mcp
