#pragma once

#include <functional>
#include <juce_core/juce_core.h>
#include <map>
#include <vector>

namespace synth {

/** One message in a local conversation's `messages` array. Same field names as
 *  AuthClient::ConversationMessage (role/content/createdAt, see Source/AI/AuthClient.h) so a
 *  history-panel UI reading either backend doesn't have to translate field names. */
struct LocalVersion;
struct LocalConversationMessage {
    juce::String role; // "user" or "assistant"
    juce::String content;
    juce::String createdAt; // ISO8601
    // A user message that was edited and sent again keeps its other wordings here, each with the chat that followed
    // it (text only: the project copy of a version is never saved). `versionShown` is the wording this record's own
    // `content` and the messages after it are; its entry in `versions` holds the same, so the list is complete.
    std::vector<LocalVersion> versions;
    int versionShown = 0;
};

/** One wording of an edited message and the messages that came after it (each may carry versions of its own). */
struct LocalVersion {
    juce::String text;
    std::vector<LocalConversationMessage> messages;
};

/** Header fields only — id/title/createdAt/updatedAt — surfaced by list() for a fast list view
 *  that never has to parse every conversation's full `messages` array. Same field names as
 *  AuthClient::ConversationSummary. */
struct LocalConversationSummary {
    juce::String id;
    juce::String title; // may be empty (untitled)
    juce::String createdAt;
    juce::String updatedAt;
    // How the title came about: kTitleAuto (a name the app derived) or kTitleUser (typed by the person, never
    // overwritten). A file saved before these fields existed reads as auto, unpinned, with no project.
    juce::String titleSource = "auto";
    bool pinned = false;      // pinned chats list first
    juce::String projectName; // the project the chat's song built; empty = none
    juce::String projectPath; // that project's file or folder when it was saved on disk; empty = none
    juce::String cloudId;     // the server thread this chat's turns went to (Pro); empty = the server has none
    bool hasSong = false;     // the chat holds a built song, which only this record keeps
    bool hasVersions = false; // the chat holds an edited message's other versions, which only this record keeps
    // Set only on a Pro list's rows by mergeSongChats(), never saved: the local record to open instead of the
    // server's copy, and whether the row exists on this computer only.
    juce::String localId;
    bool localOnly = false;
};

/** Full conversation: header fields flattened alongside `messages`, same shape as
 *  AuthClient::ConversationDetailResult minus its transport-result fields (ok/transportError). */
struct LocalConversation {
    juce::String id;
    juce::String title;
    juce::String createdAt;
    juce::String updatedAt;
    juce::String titleSource = "auto";
    bool pinned = false;
    juce::String projectName;
    juce::String projectPath;
    std::vector<LocalConversationMessage> messages;
    juce::String cloudId; // see LocalConversationSummary
    bool hasSong = false;
    bool hasVersions = false;
};

/**
 * @class LocalHistoryStore
 * @brief One JSON file per conversation under
 *        `<userAppData>/<kSettingsFolderName>/History/<id>.json` — the local half of the
 *        local-first/cloud-as-sync history design. Every session writes here regardless of plan;
 *        Pro sessions additionally sync via the server's `x-conversation-id` mechanism
 *        (AIIntegrationService::setConversationId(), see docs/ai/history.md#local-history).
 *
 * Follows SnippetManager's exact convention (Source/SnippetManager.h): static methods taking an
 * explicit directory (so tests never touch the real per-user location), a
 * getDefaultHistoryDirectory() for production callers, and JSON transform functions kept
 * pure/filesystem-free so they're separately testable.
 *
 * No file-locking, consistent with every other local-storage class in this codebase
 * (SnippetManager, ThemeManager, DeviceIdStore). The multi-instance concurrent-write hazard is
 * avoided by construction instead of locking: one conversation file per app/plugin-instance
 * *session*, keyed by a session-scoped id no other instance ever writes to — mirroring how the
 * cloud side keys history per session via x-conversation-id. list() scanning all files can very
 * rarely race a torn write from another live instance; accepted, same as the classes above.
 */
class LocalHistoryStore {
public:
    // The two values of a conversation's titleSource.
    static const juce::String kTitleAuto;
    static const juce::String kTitleUser;

    // Retention sentinel: "keep forever" — save() skips age-based pruning, but the hard cap below
    // still applies.
    static constexpr int kRetainForever = -1;

    // Engineering backstop against unbounded disk growth, independent of the user's retention
    // setting — not user-facing.
    static constexpr int kHardCapFiles = 2000;

    // Default retention (days), used both as the Settings UI default and whenever a persisted
    // retentionDays value isn't one of the offered choices (see save()'s doc comment).
    static constexpr int kDefaultRetentionDays = 180;

    /** `<userAppData>/<kSettingsFolderName>/History`, created on demand. Mirrors
     *  SnippetManager::getDefaultSnippetsDirectory(). */
    static juce::File getDefaultHistoryDirectory();

    /** A fresh id for a new session-scoped conversation. */
    static juce::String newConversationId();

    // ---- Pure JSON transforms (no filesystem) ------------------------------------------

    static juce::var conversationToVar(const LocalConversation& conversation);

    /** Parses `v` into `out`. Returns false (leaving `out` untouched) when `v` isn't a
     *  well-formed conversation object with a non-empty "id" — same "unreadable means absent"
     *  contract as SnippetManager::loadSnippet(). */
    static bool conversationFromVar(const juce::var& v, LocalConversation& out);

    /** Header-only parse (id, title, dates, titleSource, pinned, project) — skips walking `messages`, for list()'s
     *  fast path. Same failure contract as conversationFromVar(). */
    static bool summaryFromVar(const juce::var& v, LocalConversationSummary& out);

    /** Header fields from the START of a saved file's text (what list() reads first, never the messages): true only
     *  when its flat string fields up to `"messages"` were read and the id is not empty. False means "ask the full
     *  parse", not "corrupt". */
    static bool summaryFromHead(const juce::String& head, LocalConversationSummary& out);

    // ---- Persistence --------------------------------------------------------------------

    /** `dir/<id>.json`, or an empty File when `id` sanitises to nothing. */
    static juce::File fileForId(const juce::File& dir, const juce::String& id);

    /** Rewrites `dir/<id>.json` whole (no locking — see class comment). After a successful write,
     *  prunes conversations older than `retentionDays` by `updatedAt` (kRetainForever skips age
     *  pruning), then enforces kHardCapFiles regardless. Any `retentionDays` outside
     *  {30, 90, 180, 365, kRetainForever} is treated as kDefaultRetentionDays, so a hand-edited
     *  settings value (e.g. a stray 0) can't accidentally prune everything. */
    static bool save(const juce::File& dir, const LocalConversation& conversation, int retentionDays);

    /** Every readable conversation's header fields, sorted by updatedAt descending (most recent
     *  first — ISO8601 timestamps sort lexicographically the same as chronologically). Skips
     *  unreadable/corrupt files rather than surfacing a broken row. */
    static std::vector<LocalConversationSummary> list(const juce::File& dir);

    /** Full conversation including messages. Returns false (out untouched) when missing/corrupt. */
    static bool get(const juce::File& dir, const juce::String& id, LocalConversation& out);

    static bool deleteOne(const juce::File& dir, const juce::String& id);

    /** Gives the saved conversation `id` the name `newTitle` (trimmed) as a user title, keeping everything else,
     *  its updatedAt included (a rename never reorders the list). False when missing, unreadable or the name is empty.
     */
    static bool rename(const juce::File& dir, const juce::String& id, const juce::String& newTitle);

    /** Pins or unpins the saved conversation `id`, keeping everything else. False when missing or unreadable. */
    static bool setPinned(const juce::File& dir, const juce::String& id, bool pinned);

    // ---- Cloud rows: a local overlay ----------------------------------------------------
    // A Pro account's list comes from the server, which this app never changes. A rename, pin or delete of one of
    // its rows is kept here instead, by conversation id, and laid over the server's list each time it is shown.

    struct OverlayEntry {
        juce::String title; // empty = the server's name stands
        bool pinned = false;
        bool hidden = false; // "deleted": the row is left out of the list on this computer
    };

    static std::map<juce::String, OverlayEntry> loadOverlay(const juce::File& dir);
    static bool saveOverlay(const juce::File& dir, const std::map<juce::String, OverlayEntry>& overlay);
    /** Applies `overlay` to a cloud list: user titles and pins set, hidden rows dropped. */
    static void applyOverlay(std::vector<LocalConversationSummary>& list,
                             const std::map<juce::String, OverlayEntry>& overlay);
    /** Edits one id's overlay entry through `change` and writes the file. */
    static bool editOverlay(const juce::File& dir, const juce::String& id,
                            const std::function<void(OverlayEntry&)>& change);
    /** A Pro list with the built songs the server does not keep. A local record with a song marks the server row of
     *  its thread to open from this computer (unless the server's copy is clearly newer, written elsewhere); one the
     *  server has no thread for is added as a local-only row. Newest first. */
    static std::vector<LocalConversationSummary> mergeSongChats(std::vector<LocalConversationSummary> cloud,
                                                                const std::vector<LocalConversationSummary>& local);

    /** Forgets every overlay entry (the cloud history was cleared). */
    static void clearOverlay(const juce::File& dir);

    /** Deletes every conversation file in `dir`. Returns the number actually deleted. */
    static int deleteAll(const juce::File& dir);

private:
    static bool edit(const juce::File& dir, const juce::String& id,
                     const std::function<void(LocalConversation&)>& change);
    static void pruneOldConversations(const juce::File& dir, int retentionDays);
    static int sanitiseRetentionDays(int retentionDays);
};

} // namespace synth
