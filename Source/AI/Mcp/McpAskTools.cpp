// Concern: the two tools that let an outside agent ask Agent Synth's own AI. A tool never waits for the AI: the server
// serves one connection at a time and runs every tool on the message thread under a 60 s deadline, while a song takes
// minutes. So ask_agent_synth starts a job and returns at once, and get_ask_result reads where it is.

#include "AI/Mcp/McpAskTools.h"
#include <cmath>

namespace synth::mcp {

namespace {

constexpr const char* kAsk = "ask_agent_synth";
constexpr const char* kResult = "get_ask_result";

constexpr const char* kOffRefusal =
    "Agent Synth's AI is off for agents. Turn on \"Let agents use Agent Synth's AI\" in "
    "Settings > Preferences > AI.";

juce::var askObject() { return juce::var(new juce::DynamicObject()); }

juce::var schemaWith(const char* argument, const char* type, const juce::String& description) {
    auto property = askObject();
    property.getDynamicObject()->setProperty("type", type);
    property.getDynamicObject()->setProperty("description", description);
    auto properties = askObject();
    properties.getDynamicObject()->setProperty(argument, property);
    auto schema = askObject();
    schema.getDynamicObject()->setProperty("type", "object");
    schema.getDynamicObject()->setProperty("properties", properties);
    schema.getDynamicObject()->setProperty("required", juce::Array<juce::var>{argument});
    return schema;
}

juce::var tool(const char* name, const juce::String& title, const juce::String& description, juce::var schema,
               bool readOnly) {
    auto result = askObject();
    auto* t = result.getDynamicObject();
    t->setProperty("name", name);
    t->setProperty("title", title);
    t->setProperty("description", description);
    t->setProperty("inputSchema", schema);
    auto annotations = askObject();
    annotations.getDynamicObject()->setProperty("readOnlyHint", readOnly);
    if (!readOnly) {
        annotations.getDynamicObject()->setProperty("destructiveHint", true);
        annotations.getDynamicObject()->setProperty("idempotentHint", false);
    }
    t->setProperty("annotations", annotations);
    return result;
}

McpToolResult ask(const juce::var& arguments, AgentAskTarget& target, bool allowed) {
    if (!allowed)
        return {true, kOffRefusal};
    const auto request = arguments.getProperty("request", {});
    if (!request.isString())
        return {true, "`request` must be a string: what to ask Agent Synth's AI, in plain words."};
    const auto text = request.toString().trim();
    if (text.isEmpty())
        return {true, "`request` is empty. Say what you want, for example \"add a reverb to the lead\"."};
    if (text.length() > kMaxAskChars)
        return {true, "`request` is " + juce::String(text.length()) + " characters; keep it under " +
                          juce::String(kMaxAskChars) + "."};
    juce::String refusal;
    const int job = target.startAgentAsk(text, refusal);
    if (job <= 0)
        return {true, refusal.isNotEmpty() ? refusal : juce::String("Agent Synth's AI could not take the request.")};
    const auto jobText = juce::String(job);
    return {false, "Sent to Agent Synth's AI as a chat message (job " + jobText +
                       "); it shows in the AI chat. An edit takes about half a minute, a full song a few minutes. "
                       "Call get_ask_result with {\"job\": " +
                       jobText + "} every 10 seconds until it says Done or Failed."};
}

McpToolResult result(const juce::var& arguments, const AgentAskTarget& target) {
    const auto job = arguments.getProperty("job", {});
    const bool number = job.isInt() || job.isInt64() || job.isDouble();
    const auto id = number ? static_cast<double>(job) : job.toString().trim().getDoubleValue();
    if (id < 1.0 || id > 1.0e9 || id != std::floor(id))
        return {true, "`job` must be the job number ask_agent_synth gave."};
    const auto found = target.agentAskResult(static_cast<int>(id));
    if (!found)
        return {true,
                "There is no job " + juce::String(static_cast<int>(id)) + ". Use the number ask_agent_synth gave."};
    switch (found->state) {
    case AgentAskResult::State::working:
        return {false, "Working: " + found->text};
    case AgentAskResult::State::done:
        return {false, "Done: " + found->text};
    case AgentAskResult::State::failed:
        break;
    }
    return {true, "Failed: " + found->text};
}

} // namespace

juce::Array<juce::var> askToolList() {
    return {
        tool(kAsk, "Ask Agent Synth's AI",
             "Asks Agent Synth's own AI for a song or a big edit, as if the person typed it into the app's AI chat: "
             "it shows there, counts against the person's AI uses like a chat message they send, and its result is "
             "applied to the project as one undo step they can take back. Returns a job number at once; then call "
             "get_ask_result with it.",
             schemaWith("request", "string",
                        "What to ask, in plain words, up to " + juce::String(kMaxAskChars) +
                            " characters. For example \"write a dark drum and bass song\" or \"add a reverb and a "
                            "delay to the lead\"."),
             false),
        tool(kResult, "Read an ask's result",
             "Where an ask_agent_synth job is: Working (with what it is doing), Done (with what changed) or Failed "
             "(with why). Call it every 10 seconds until Done or Failed.",
             schemaWith("job", "integer", "The job number ask_agent_synth gave."), true),
    };
}

bool isAskTool(const juce::String& name) { return name == kAsk || name == kResult; }

McpToolResult callAskTool(const juce::String& name, const juce::var& arguments, AgentAskTarget& target, bool allowed) {
    if (name == kAsk)
        return ask(arguments, target, allowed);
    return result(arguments, target);
}

} // namespace synth::mcp
