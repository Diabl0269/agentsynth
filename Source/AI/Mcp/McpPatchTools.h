#pragma once

#include "AI/Mcp/McpProtocol.h"

namespace synth {
class AIIntegrationService;
}

// McpPatchTools.h: the four tools an outside agent gets (docs/ai/mcp-server.md#tools): read the patch, read the module
// catalog and the patch format, and apply a patch through the AI's own untrusted, undoable apply.
namespace synth::mcp {

class McpPatchTools : public McpTools {
public:
    /** `ai` must outlive this. */
    explicit McpPatchTools(AIIntegrationService& ai);

    juce::var listTools() override;
    bool hasTool(const juce::String& name) const override;
    McpToolResult callTool(const juce::String& name, const juce::var& arguments) override;

private:
    McpToolResult applyPatch(const juce::var& arguments);

    AIIntegrationService& ai_;
};

} // namespace synth::mcp
