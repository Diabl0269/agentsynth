#pragma once

#include "AI/Mcp/McpAgentAsk.h"
#include "AI/Mcp/McpProtocol.h"

// McpAskTools.h: ask_agent_synth and get_ask_result (docs/ai/mcp-server.md#asking-agent-synths-ai), listed by
// McpPatchTools when the app has an ask target.
namespace synth::mcp {

inline constexpr int kMaxAskChars = 2000;

/** The two tools' entries for tools/list. */
juce::Array<juce::var> askToolList();

bool isAskTool(const juce::String& name);

/** Runs `name`. `allowed` is the second switch: off, ask_agent_synth refuses and sends nothing. */
McpToolResult callAskTool(const juce::String& name, const juce::var& arguments, AgentAskTarget& target, bool allowed);

} // namespace synth::mcp
