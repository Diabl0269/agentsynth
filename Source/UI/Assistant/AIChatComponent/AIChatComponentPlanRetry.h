#pragma once

#include "AIChatComponent.h"
#include <optional>

namespace synth {

/**
 * The one retry of a refused hosted edit plan (docs/ai/chat-component.md). The answer
 * whose plan the preview refused stays in the chat; the same request goes out again at once, on the same turn and
 * with the same context, with the engine's own reason added for the model. A request is retried at most once, and
 * only when it asked a hosted provider for a project edit plan: never a local model, a song, an answer without a
 * plan, a replayed chat or a failed request.
 */
struct AIChatComponent::PlanRetry {
    explicit PlanRetry(AIChatComponent& owner)
        : chat(owner) {}

    /** A new request from the user: one retry is allowed again. */
    void beginRequest();
    /** The text the model gets for `text` (already carrying its context). Called as a request is dispatched: it
     *  notes whether this request asked a hosted provider for a project plan, and on the retry adds the reason. */
    juce::String modelText(const juce::String& text, bool projectPlan);
    /** The request in flight is the retry. */
    bool isRetry() const noexcept { return retrying_; }
    /** The engine's reason when `answer` (carrying `plan`) is the refused plan of a request that may still be
     *  retried; nothing otherwise. */
    std::optional<juce::String> reasonToRetry(const MessageData& answer, const juce::var& plan) const;
    /** Sends the request again on `turn`, telling the model why `reason` made the last plan unusable. */
    void retry(size_t turn, const juce::String& reason);

private:
    AIChatComponent& chat;
    bool eligible_ = false; // the request in flight asked a hosted provider for a project plan
    bool retrying_ = false;
    juce::String reason_;
};

} // namespace synth
