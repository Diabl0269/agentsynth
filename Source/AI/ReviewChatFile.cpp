#include "ReviewChatFile.h"
#include "JsonDepth.h"
#include <atomic>

namespace synth::reviewchat {

namespace {

constexpr const char* kReviewKey = "review";
std::atomic<bool> gAllowed{false};

bool wellFormed(const std::vector<LocalConversationMessage>& messages) {
    for (const auto& message : messages) {
        if (message.role != "user" && message.role != "assistant")
            return false;
        // An answer's content holds the plan as JSON text of its own, parsed when the chat is shown.
        if (jsonNestingDepth(message.content) > kMaxSavedJsonDepth)
            return false;
        for (const auto& version : message.versions)
            if (!wellFormed(version.messages))
                return false;
    }
    return true;
}

bool saysSomething(const std::vector<LocalConversationMessage>& messages) {
    for (const auto& message : messages)
        if (message.content.trim().isNotEmpty())
            return true;
    return false;
}

} // namespace

void allowForProcess(bool allow) { gAllowed.store(allow); }
bool isAllowed() { return gAllowed.load(); }

juce::String write(const juce::File& bundleDir, const Contents& contents) {
    if (!saysSomething(contents.conversation.messages))
        return "no chat to save";
    const auto root = LocalHistoryStore::conversationToVar(contents.conversation);
    const auto fits = [](const juce::String& text) { return (juce::int64)text.getNumBytesAsUTF8() <= kMaxBytes; };
    auto text = juce::JSON::toString(root, true);
    if (!fits(text))
        return "the chat is too large to save";
    if (contents.review.isObject()) {
        root.getDynamicObject()->setProperty(kReviewKey, contents.review);
        if (const auto whole = juce::JSON::toString(root, true); fits(whole))
            text = whole;
    }
    const auto file = bundleDir.getChildFile(kFileName);
    return file.replaceWithText(text) ? juce::String() : "could not write " + file.getFullPathName();
}

std::optional<Contents> read(const juce::File& bundleDir) {
    if (!isAllowed())
        return std::nullopt;
    const auto file = bundleDir.getChildFile(kFileName);
    if (!file.existsAsFile() || file.getSize() > kMaxBytes)
        return std::nullopt;
    const auto text = file.loadFileAsString();
    if (jsonNestingDepth(text) > kMaxSavedJsonDepth)
        return std::nullopt;
    const auto root = juce::JSON::parse(text);
    Contents contents;
    if (!LocalHistoryStore::conversationFromVar(root, contents.conversation) ||
        !wellFormed(contents.conversation.messages) || !saysSomething(contents.conversation.messages))
        return std::nullopt;
    contents.review = root.getProperty(kReviewKey, {});
    return contents;
}

} // namespace synth::reviewchat
