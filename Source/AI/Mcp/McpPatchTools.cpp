// Concern: what each agent tool does. Every read goes through the AI's own context and catalog, and every write
// through AIIntegrationService::applyAgentPatch, i.e. the untrusted validatePatch path, the structural gate, one undo
// step and the same canvas notifications as an Apply in the chat. The ask tools (McpAskTools.cpp) reach only the chat's
// own send, behind the person's second switch. Nothing else in the app is reachable from here.

#include "AI/Mcp/McpPatchTools.h"
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AI/Mcp/McpAskTools.h"
#include "AI/Mcp/McpToolReplies.h"

namespace synth::mcp {

namespace {

constexpr const char* kGetPatch = "get_patch";
constexpr const char* kGetModuleCatalog = "get_module_catalog";
constexpr const char* kGetPatchSchema = "get_patch_schema";
constexpr const char* kApplyPatch = "apply_patch";

juce::var object() { return juce::var(new juce::DynamicObject()); }

juce::var emptyInputSchema() {
    auto schema = object();
    schema.getDynamicObject()->setProperty("type", "object");
    schema.getDynamicObject()->setProperty("properties", object());
    return schema;
}

juce::var readOnlyTool(const juce::String& name, const juce::String& title, const juce::String& description) {
    auto tool = object();
    auto* t = tool.getDynamicObject();
    t->setProperty("name", name);
    t->setProperty("title", title);
    t->setProperty("description", description);
    t->setProperty("inputSchema", emptyInputSchema());
    auto annotations = object();
    annotations.getDynamicObject()->setProperty("readOnlyHint", true);
    t->setProperty("annotations", annotations);
    return tool;
}

// A read-only tool with one optional list argument.
juce::var listArgumentTool(const juce::String& name, const juce::String& title, const juce::String& description,
                           const char* argument, const char* itemType, const juce::String& argumentDescription) {
    auto items = object();
    items.getDynamicObject()->setProperty("type", itemType);
    auto list = object();
    list.getDynamicObject()->setProperty("type", "array");
    list.getDynamicObject()->setProperty("items", items);
    list.getDynamicObject()->setProperty("description", argumentDescription);
    auto properties = object();
    properties.getDynamicObject()->setProperty(argument, list);
    auto tool = readOnlyTool(name, title, description);
    auto schema = emptyInputSchema();
    schema.getDynamicObject()->setProperty("properties", properties);
    tool.getDynamicObject()->setProperty("inputSchema", schema);
    return tool;
}

juce::var applyPatchTool() {
    auto patch = object();
    patch.getDynamicObject()->setProperty("type", "object");
    patch.getDynamicObject()->setProperty(
        "description", "The patch: {\"nodes\": [{\"id\", \"type\", \"params\"}], \"connections\": [{\"src\", "
                       "\"srcPort\", \"dst\", \"dstPort\"}], optional \"modulations\" and, in a merge, \"remove\" "
                       "(ids). In a merge, ids of modules already in the patch (from get_patch) edit those modules.");
    auto mode = object();
    mode.getDynamicObject()->setProperty("type", "string");
    mode.getDynamicObject()->setProperty("enum", juce::Array<juce::var>{"merge", "replace"});
    mode.getDynamicObject()->setProperty("description",
                                         "merge (default) adds to and edits the current patch; replace builds the "
                                         "whole patch anew from `patch`.");
    auto properties = object();
    properties.getDynamicObject()->setProperty("patch", patch);
    properties.getDynamicObject()->setProperty("mode", mode);
    auto schema = object();
    schema.getDynamicObject()->setProperty("type", "object");
    schema.getDynamicObject()->setProperty("properties", properties);
    schema.getDynamicObject()->setProperty("required", juce::Array<juce::var>{"patch"});

    auto tool = object();
    auto* t = tool.getDynamicObject();
    t->setProperty("name", kApplyPatch);
    t->setProperty("title", "Apply a patch");
    t->setProperty("description",
                   "Builds or changes the patch open in Agent Synth: modules appear on the canvas with their cables. "
                   "The patch is checked first and refused whole, with the reason, if anything in it is invalid. "
                   "Each apply is one undo step the person can take back. A module that makes sound must reach an "
                   "Audio Output.");
    t->setProperty("inputSchema", schema);
    auto annotations = object();
    annotations.getDynamicObject()->setProperty("destructiveHint", true);
    annotations.getDynamicObject()->setProperty("idempotentHint", false);
    t->setProperty("annotations", annotations);
    return tool;
}

} // namespace

McpPatchTools::McpPatchTools(AIIntegrationService& ai, AgentAskTarget* askTarget, std::function<bool()> askAllowed)
    : ai_(ai)
    , askTarget_(askTarget)
    , askAllowed_(std::move(askAllowed)) {}

// The ask tools are listed whenever there is a chat to ask, switch on or off, so an agent learns from the refusal
// where to turn it on.
juce::var McpPatchTools::listTools() {
    juce::Array<juce::var> tools{
        listArgumentTool(kGetPatch, "Read the patch",
                         "The patch open in Agent Synth as JSON: every module (id, type, parameters) and every cable. "
                         "Read it before a merge so the ids line up. A patch too large for one reply comes without "
                         "parameters; ask for them with `ids`.",
                         "ids", "integer", "Only these modules (and the cables touching them)."),
        listArgumentTool(kGetModuleCatalog, "List the modules",
                         "Every module type a patch may use, one line each: what it does, its port numbers for "
                         "`connections` and how many parameters it has. Pass `types` to get the parameter ids, ranges "
                         "and choices of the modules you are going to use.",
                         "types", "string", "Module type names, as the list spells them."),
        readOnlyTool(kGetPatchSchema, "Read the patch format", "The JSON schema that apply_patch's `patch` follows."),
        applyPatchTool(),
    };
    if (askTarget_ != nullptr)
        tools.addArray(askToolList());
    return tools;
}

bool McpPatchTools::hasTool(const juce::String& name) const {
    return name == kGetPatch || name == kGetModuleCatalog || name == kGetPatchSchema || name == kApplyPatch ||
           (askTarget_ != nullptr && isAskTool(name));
}

McpToolResult McpPatchTools::callTool(const juce::String& name, const juce::var& arguments) {
    if (name == kGetPatch)
        return withinLimit({false, patchText(ai_.getPatchContext(), arguments.getProperty("ids", {}))});
    if (name == kGetModuleCatalog)
        return withinLimit(moduleCatalog(arguments.getProperty("types", {})));
    if (name == kGetPatchSchema)
        return withinLimit({false, juce::JSON::toString(AIStateMapper::getPatchSchema(), true)});
    if (name == kApplyPatch)
        return withinLimit(applyPatch(arguments));
    if (askTarget_ != nullptr && isAskTool(name))
        return withinLimit(callAskTool(name, arguments, *askTarget_, askAllowed_ && askAllowed_()));
    return {true, "unknown tool \"" + name + "\""};
}

// A patch sent as a JSON string is accepted too (some clients stringify nested objects); either way it is serialised
// and handed to the same untrusted apply the chat uses, which parses and validates it again from scratch.
McpToolResult McpPatchTools::applyPatch(const juce::var& arguments) {
    auto patch = arguments.getProperty("patch", {});
    if (patch.isString() && !isNestedTooDeeply(patch.toString()))
        patch = juce::JSON::parse(patch.toString());
    if (patch.getDynamicObject() == nullptr)
        return {true, "`patch` must be a JSON object with \"nodes\" (see get_patch_schema)."};
    const auto mode = arguments.getProperty("mode", "merge").toString();
    if (mode != "merge" && mode != "replace")
        return {true, "`mode` must be \"merge\" or \"replace\"."};

    const bool merge = mode == "merge";
    if (!ai_.applyAgentPatch(juce::JSON::toString(patch), merge))
        return {true, "Refused, nothing changed: " + ai_.getLastPatchError()};
    const auto now = juce::JSON::parse(ai_.getPatchContext());
    const auto count = [&now](const char* key) {
        const auto* list = now.getProperty(key, {}).getArray();
        return list != nullptr ? list->size() : 0;
    };
    const auto counted = [](int n, const char* noun) { return juce::String(n) + " " + noun + (n == 1 ? "" : "s"); };
    const bool asMerge = merge || ai_.didLastPatchRepairMode();
    return {false, juce::String("Applied as a ") + (asMerge ? "merge" : "replace") +
                       (asMerge && !merge ? " (the replace referred to modules already in the patch)" : "") +
                       ". The patch now has " + counted(count("nodes"), "module") + " and " +
                       counted(count("connections"), "cable") + ". The person can undo it in one step."};
}

} // namespace synth::mcp
