#pragma once

#include "AI/LocalHistoryStore.h"
#include "AI/ReviewChatFile.h"
#include "AIChatComponent.h"
#include <optional>

namespace synth {

/**
 * The open chat as a saved conversation and back: what History saves and restores, and the fuller copy a project
 * bundle carries for a reviewer (docs/ai/history.md#a-chat-inside-a-project). Message thread only.
 */
struct AIChatComponent::SavedChat {
    /** Writes the chat's messages, title and song/version flags into `out`; its id, dates and project are the
     *  caller's. Notices are left out. */
    static void capture(const AIChatComponent& chat, LocalConversation& out);
    /** Replaces the chat with `saved`: the bubbles, their versions and what the model remembers. `followUpsId` is the
     *  conversation whose hidden follow-ups apply. The caller adopts the identity and redraws. */
    static void replay(AIChatComponent& chat, const LocalConversation& saved, const juce::String& followUpsId);

    /** The chat for a project bundle, under an id of its own and naming no project; nullopt when it is empty. */
    static std::optional<reviewchat::Contents> forReview(const AIChatComponent& chat);
    /** Shows a bundle's chat as a new conversation: nothing in History is read or written, and the next exchange
     *  saves it under a fresh id. Cards read as they did when saved, and their Undo works when its states still fit
     *  the project now open in `graph`, which came from `bundleDir`. Stops a request in flight. */
    static void showForReview(AIChatComponent& chat, const reviewchat::Contents& contents, const juce::File& bundleDir,
                              const juce::AudioProcessorGraph& graph);
    /** Puts the keys in the message field, its caret after any text there. A window that is still opening cannot take
     *  them yet, so this tries again for a few seconds, until the person clicks somewhere. */
    static void focusField(AIChatComponent& chat);
};

} // namespace synth
