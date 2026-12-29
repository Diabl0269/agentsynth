#pragma once

#include "LocalHistoryStore.h"
#include <juce_core/juce_core.h>
#include <optional>

/**
 * The conversation a project bundle can carry for a reviewer (docs/ai/history.md#a-chat-inside-a-project):
 * `<bundle>/review-chat.json`, written by test mode only, in LocalHistoryStore's format plus one `review` key.
 *
 * Reading is off unless the process allowed it, and only a build compiled with test mode does (Source/Main.cpp), so a
 * project somebody shares can never put a chat into a released app. What is read is still treated as untrusted.
 */
namespace synth::reviewchat {

inline constexpr const char* kFileName = "review-chat.json";
/** A larger file is never read, and never written. */
inline constexpr juce::int64 kMaxBytes = 64 * 1024 * 1024;

/** Lets this process read the file. Off by default. */
void allowForProcess(bool allow);
bool isAllowed();

struct Contents {
    LocalConversation conversation;
    /** What the history format has no place for: the cards as they stood and their Undo states (the chat panel writes
     *  and reads it; void when there is none). */
    juce::var review;
};

/** Writes the file into `bundleDir`, replacing the one there. The `review` part is left out when it would not fit
 *  under kMaxBytes. Returns an empty string, or why nothing was written. */
juce::String write(const juce::File& bundleDir, const Contents& contents);

/** The conversation in `bundleDir`; nullopt when reading is not allowed, there is no file, or the file is not a
 *  well-formed conversation with at least one message. */
std::optional<Contents> read(const juce::File& bundleDir);

} // namespace synth::reviewchat
