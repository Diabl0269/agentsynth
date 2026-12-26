#pragma once

#include <juce_core/juce_core.h>
#include <optional>

// McpAgentAsk.h: what an outside agent's ask_agent_synth reaches (docs/ai/mcp-server.md#asking-agent-synths-ai). The
// app's AI chat implements it, so an agent's request goes out exactly as a typed one does. Message thread only.
namespace synth::mcp {

/** The settings key of "Let agents use Agent Synth's AI"; absent means off. */
inline constexpr const char* kAgentAiEnabledSettingKey = "agentAiEnabled";

struct AgentAskResult {
    enum class State { working, done, failed };
    State state = State::working;
    juce::String text;
};

class AgentAskTarget {
public:
    virtual ~AgentAskTarget() = default;
    /** Sends `request` as a chat message. The job's id (> 0), or 0 with `refusal` set when nothing was sent. */
    virtual int startAgentAsk(const juce::String& request, juce::String& refusal) = 0;
    /** Where job `job` is now; nothing for a job this target never started (or has forgotten). */
    virtual std::optional<AgentAskResult> agentAskResult(int job) const = 0;
};

} // namespace synth::mcp
