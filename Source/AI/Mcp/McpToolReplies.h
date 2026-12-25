#pragma once

#include "AI/Mcp/McpProtocol.h"

// McpToolReplies.h: keeping what the agent tools answer small enough for the agent's client to take in one reply
// (docs/ai/mcp-server.md#reply-size).
namespace synth::mcp {

/** No tool result is longer than this (about 20,000 tokens). */
constexpr int kMaxToolResultChars = 60000;

/** `result`, or a plain tool error saying how long it was when it is over the limit. */
McpToolResult withinLimit(McpToolResult result);

/** get_module_catalog. With no `types`: one line per module type (purpose, port numbers, parameter count). With an
 *  array of type names (or that array as a string): those modules' full catalog entries. */
McpToolResult moduleCatalog(const juce::var& types);

/** get_patch over `patchJson`: the modules in `ids` (all when empty) and the cables touching them. Over the limit, the
 *  modules come without their parameters. */
juce::String patchText(const juce::String& patchJson, const juce::var& ids);

} // namespace synth::mcp
