#pragma once

#include "AIChatComponent.h"
#include "EditBubbleSpec.h"
#include <map>

namespace synth {

/**
 * Editing a message already sent (docs/ai/chat-component.md#edit-a-sent-message-with-versions): the in-place editor,
 * the question about work done after the message, and the versions an edit leaves. Every anchor is a message id
 * (MessageData::id), never an index. A version is the wording plus the messages after it plus the project as it stood
 * when that version was left; the project copies and the model history copies are session-only and gone after a
 * project opens, while the wordings and their chats are saved with the conversation.
 */
struct AIChatComponent::EditVersions {
    explicit EditVersions(AIChatComponent& owner);
    ~EditVersions();

    /** One wording of a message and what followed it. The shown version's own text and tail live in the chat. */
    struct Version {
        juce::String text;
        std::vector<MessageData> tail;
        std::shared_ptr<const planrevert::PlanSnapshot> endState;
        std::vector<AIProvider::Message> history;
        bool hasHistory = false;
    };
    struct Entry {
        std::vector<Version> versions;
        int shown = 0;
        bool projectless = false; // no project copies (a reopened chat, or a project opened since)
        std::shared_ptr<const planrevert::PlanSnapshot> shownAt; // the project when the shown version began
    };

    /** What the project and the model had when a user message went out. Session only. */
    struct Mark {
        std::shared_ptr<const planrevert::PlanSnapshot> before;
        int serial = 0;
        std::vector<AIProvider::Message> history;
    };

    /** The user message `m` was just added to the chat: remembers the project and the history before it. */
    void noteSent(MessageData& m);
    /** A project opened: the copies belong to the one they were taken in. */
    void dropSnapshots();
    /** A new or restored chat. */
    void clear();

    EditBubbleSpec specFor(const MessageData& m);

    /** The pencil or the Up key. False when the message cannot be edited now. */
    bool beginEdit(std::int64_t id);
    bool beginEditLast();
    /** Esc: closes the question first, then the editor. False when neither was open. */
    bool cancel();
    bool isEditing() const noexcept { return editingId_ != 0; }
    bool isAsking() const noexcept { return asking_; }
    std::int64_t editingId() const noexcept { return editingId_; }
    void submit(const juce::String& text);
    void askBelow();
    void goBack();
    /** Shows version `shown + delta` of message `id`, restoring its project and setting the model's history. */
    void step(std::int64_t id, int delta);

    int versionCount(std::int64_t id) const;
    int shownVersion(std::int64_t id) const;
    const std::vector<EditQuestionRow>& questionRows() const noexcept { return rows_; }
    const Mark* markOf(std::int64_t id) const;

    /** The versions of a saved message and the chat they carry, to and from the local record. */
    LocalConversationMessage toLocal(const std::vector<MessageData>& seq, size_t i, const juce::String& when) const;
    void restoreAll(const std::vector<LocalConversationMessage>& saved);
    /** A message as a replayed turn reads (the plan card, the song, the quotes), shared with restoring a chat. */
    MessageData replayed(const juce::String& role, juce::String content);

    /** Brings a message into view, moving the list no more than it must. */
    void showBubble(size_t index);

    AIChatComponent& chat;

private:
    struct Analysis {
        std::vector<EditQuestionRow> rows;
        bool hasWork = false, canGoBack = false;
    };
    int indexOf(std::int64_t id) const;
    bool canAct() const;
    Analysis analyse(size_t index);
    void rebuild();
    void focusIn(size_t index, const char* id);
    void resend(std::int64_t id, const juce::String& text, bool restoreBefore);
    void switchTo(std::int64_t id, int target, bool restoreProject);
    void onUndoSettled();
    void ensureUndoHook();
    void later(std::function<void(EditVersions&)> action);
    std::vector<AIProvider::Message> historyUpTo(size_t count) const;
    void restoreEntry(const std::vector<MessageData>& seq, size_t i, const LocalConversationMessage& saved);

    std::map<std::int64_t, Entry> entries_;
    std::map<std::int64_t, Mark> marks_;
    std::int64_t editingId_ = 0;
    juce::String draft_;
    bool asking_ = false;
    bool askFresh_ = false;
    bool goBackOk_ = false;
    std::vector<EditQuestionRow> rows_;
    juce::String pendingQuote_;
    std::shared_ptr<void> undoHook_;
    juce::Component probe_;
};

} // namespace synth
