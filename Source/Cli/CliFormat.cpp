// Concern: turning a reply's JSON into readable lines. No sockets or files here.

#include "Cli/CliFormat.h"
#include "AI/Mcp/McpProtocol.h"

namespace synth::cli {

namespace {

juce::String compact(const juce::var& value) { return juce::JSON::toString(value, true); }

// A plain number or word as it is; anything with structure or spaces as JSON, so the line stays unambiguous.
juce::String shown(const juce::var& value) {
    if (value.isBool())
        return static_cast<bool>(value) ? "true" : "false";
    if (value.isInt() || value.isInt64() || value.isDouble())
        return value.toString();
    if (value.isString() && value.toString().isNotEmpty() && !value.toString().containsAnyOf(" \t\r\n=\""))
        return value.toString();
    return compact(value);
}

juce::var parsed(const juce::String& text) {
    if (synth::mcp::isNestedTooDeeply(text))
        return {};
    return juce::JSON::parse(text);
}

// " key=value" for every property of `object` not named in `skip`.
juce::String otherFields(const juce::var& object, const juce::StringArray& skip) {
    juce::String out;
    if (auto* o = object.getDynamicObject())
        for (const auto& property : o->getProperties())
            if (!skip.contains(property.name.toString()))
                out << " " << property.name.toString() << "=" << shown(property.value);
    return out;
}

juce::String cableLine(const juce::var& cable) {
    return "  " + cable["src"].toString() + ":" + cable["srcPort"].toString() + " -> " + cable["dst"].toString() + ":" +
           cable["dstPort"].toString() + otherFields(cable, {"src", "srcPort", "dst", "dstPort"}) + "\n";
}

juce::String parameterLine(const juce::var& param) {
    auto line = "  " + param["id"].toString() + "  " + param["kind"].toString();
    if (param.hasProperty("min"))
        line << " " << shown(param["min"]) << ".." << shown(param["max"]);
    if (const auto* choices = param["choices"].getArray()) {
        juce::StringArray names;
        for (const auto& choice : *choices)
            names.add(choice.toString());
        line << " (" << names.joinIntoString(", ") << ")";
    }
    if (param.hasProperty("default"))
        line << " default " << shown(param["default"]);
    if (static_cast<bool>(param["modulatable"]))
        line << ", modulatable";
    return line + otherFields(param, {"id", "kind", "min", "max", "choices", "default", "modulatable"}) + "\n";
}

} // namespace

juce::String formatPatch(const juce::String& text) {
    const auto patch = parsed(text);
    const auto* nodes = patch["nodes"].getArray();
    const auto* cables = patch["connections"].getArray();
    if (nodes == nullptr || cables == nullptr)
        return text;
    juce::String out;
    out << "Modules (" << nodes->size() << "):\n";
    for (const auto& node : *nodes) {
        out << "  " << node["id"].toString() << "  " << node["type"].toString()
            << otherFields(node, {"id", "type", "params"});
        out << otherFields(node["params"], {}) << "\n";
    }
    out << "Cables (" << cables->size() << "), module:port -> module:port:\n";
    for (const auto& cable : *cables)
        out << cableLine(cable);
    for (const auto& property : patch.getDynamicObject()->getProperties())
        if (property.name.toString() != "nodes" && property.name.toString() != "connections")
            out << property.name.toString() << ": " << shown(property.value) << "\n";
    return out;
}

juce::String formatModules(const juce::String& text) {
    const auto catalog = parsed(text);
    const auto modules = catalog["modules"];
    auto* list = modules.getDynamicObject();
    if (list == nullptr)
        return text;
    juce::String out;
    for (const auto& module : list->getProperties()) {
        out << module.name.toString() << otherFields(module.value, {"params"}) << "\n";
        if (const auto* params = module.value["params"].getArray())
            for (const auto& param : *params)
                out << parameterLine(param);
    }
    return out;
}

juce::String formatTools(const juce::var& tools) {
    juce::String out;
    if (const auto* list = tools.getArray())
        for (const auto& tool : *list) {
            out << tool["name"].toString() << "\n  " << tool["description"].toString() << "\n";
            const auto schema = tool["inputSchema"];
            const auto properties = schema["properties"];
            const auto* required = schema["required"].getArray();
            if (auto* object = properties.getDynamicObject())
                for (const auto& property : object->getProperties()) {
                    out << "    " << property.name.toString() << " (" << property.value["type"].toString();
                    if (required != nullptr && required->contains(property.name.toString()))
                        out << ", required";
                    out << ")";
                    if (const auto* allowed = property.value["enum"].getArray()) {
                        juce::StringArray names;
                        for (const auto& value : *allowed)
                            names.add(value.toString());
                        out << " one of " << names.joinIntoString(", ");
                    }
                    out << ": " << property.value["description"].toString() << "\n";
                }
        }
    return out;
}

juce::String asJson(const juce::String& text) {
    const auto value = parsed(text);
    if (value.isObject() || value.isArray())
        return text;
    auto wrapped = juce::var(new juce::DynamicObject());
    wrapped.getDynamicObject()->setProperty("text", text);
    return juce::JSON::toString(wrapped);
}

} // namespace synth::cli
