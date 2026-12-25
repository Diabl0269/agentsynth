#pragma once

#include "AI/Mcp/McpProtocol.h"
#include <functional>

namespace synth {
class AIIntegrationService;
}

// McpPatchTools.h: the tools an outside agent gets (docs/ai/mcp-server.md#tools): read the patch, read the module
// catalog and the patch format, apply a patch through the AI's own untrusted, undoable apply, and (with an ask target)
// ask Agent Synth's own AI through the chat.
namespace synth::mcp {

class AgentAskTarget;

class McpPatchTools : public McpTools {
public:
    /** `ai` and `askTarget` must outlive this. With `askTarget`, the two ask tools are listed too; `askAllowed` says
     *  whether the person's second switch lets them send (unset: never). */
    explicit McpPatchTools(AIIntegrationService& ai, AgentAskTarget* askTarget = nullptr,
                           std::function<bool()> askAllowed = {});

    juce::var listTools() override;
    bool hasTool(const juce::String& name) const override;
    McpToolResult callTool(const juce::String& name, const juce::var& arguments) override;

private:
    McpToolResult applyPatch(const juce::var& arguments);

    AIIntegrationService& ai_;
    AgentAskTarget* askTarget_ = nullptr;
    std::function<bool()> askAllowed_;
};

} // namespace synth::mcp
