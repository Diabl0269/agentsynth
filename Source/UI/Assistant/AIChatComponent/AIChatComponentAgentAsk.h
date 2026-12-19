#pragma once

#include "AI/Mcp/McpAgentAsk.h"
#include "AIChatComponent.h"
#include <map>

namespace synth {

/**
 * An outside agent's requests (docs/ai/chat-component.md#requests-from-an-agent), sent through the chat's own
 * sendRequest exactly as a typed message, then run to the end as the person pressing the buttons would: an edit plan
 * the preview accepts is applied, a song plan is built. One job at a time; the agent polls agentAskResult.
 * Message thread only.
 */
struct AIChatComponent::AgentAsks final : mcp::AgentAskTarget {
    explicit AgentAsks(AIChatComponent& owner)
        : chat(owner) {}

    int startAgentAsk(const juce::String& request, juce::String& refusal) override;
    std::optional<mcp::AgentAskResult> agentAskResult(int job) const override;

    /** Marks `data` as the agent's when it is the message being sent for a job. */
    void stamp(MessageData& data) const;
    /** handleResponse finished: `answer` is the message it added (none on a failure, whose `error` says why). */
    void answered(std::optional<size_t> answer, const AIProvider::AIError& error, bool retrying);
    /** The request ended without an answer (a timeout). */
    void failed(const juce::String& reason);
    /** A song plan arrived as messages[index]: it is built, when the uses it needs are there. */
    void songPlanned(size_t index);
    void songFinished(const SongSession& session, const AIIntegrationService::SongBuildOutcome& outcome);
    /** The person pressed Cancel in the chat. */
    void cancelled();
    /** The chat was cleared, another chat restored or another project opened. */
    void cleared();

private:
    struct Job {
        mcp::AgentAskResult result;
        std::shared_ptr<SongSession> song; // set once the song is building: its steps are the progress
        int usesSpent = 0;                 // the uses a Done result says it spent; 0 says nothing
    };
    Job* activeJob();
    void finish(mcp::AgentAskResult::State state, const juce::String& text, int usesSpent = 0);
    juce::String refusalFor(const juce::String& request) const;
    juce::String usageSentence(int usesSpent) const;

    AIChatComponent& chat;
    std::map<int, Job> jobs_;
    int nextJob_ = 1;
    int activeJob_ = 0; // the job whose request is in the chat now; 0 when none
    bool sending_ = false;
};

} // namespace synth
