#pragma once

#include <juce_core/juce_core.h>

// McpProtocol.h: the JSON-RPC side of the local agent server (docs/ai/mcp-server.md#transport). Pure: a message body
// in, a reply body out. What the tools do is behind McpTools.
namespace synth::mcp {

/** The protocol versions this server speaks, newest first. */
juce::StringArray supportedProtocolVersions();

/** One tool's answer: text for the agent, and whether it is an error the agent should read and act on. */
struct McpToolResult {
    bool isError = false;
    juce::String text;
};

/** The tools an agent may call. Message thread only. */
class McpTools {
public:
    virtual ~McpTools() = default;
    /** The `tools` array of a tools/list result. */
    virtual juce::var listTools() = 0;
    /** False (and nothing done) when `name` is not one of listTools(). */
    virtual bool hasTool(const juce::String& name) const = 0;
    virtual McpToolResult callTool(const juce::String& name, const juce::var& arguments) = 0;
};

struct ServerIdentity {
    juce::String name = "agent-synth";
    juce::String title = "Agent Synth";
    juce::String version;
    juce::String instructions;
};

/** True when `json` nests arrays and objects deeper than any message here needs. The parser recurses once per level,
 *  so check agent text with this before parsing it. */
bool isNestedTooDeeply(const juce::String& json);

/** The reply body for one request body, or an empty string when nothing is owed (a notification or a reply). */
juce::String handleMcpBody(const juce::String& body, McpTools& tools, const ServerIdentity& identity);

} // namespace synth::mcp
