#include "AI/LocalHistoryStore.h"
#include "UserSettings.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <iostream>

using synth::LocalConversation;
using synth::LocalConversationMessage;
using synth::LocalConversationSummary;
using synth::LocalHistoryStore;

namespace {

juce::String isoDaysAgo(double days) {
    return (juce::Time::getCurrentTime() - juce::RelativeTime::days(days)).toISO8601(true);
}

LocalConversation makeConversation(const juce::String& id, const juce::String& title, const juce::String& updatedAt) {
    LocalConversation c;
    c.id = id;
    c.title = title;
    c.createdAt = updatedAt;
    c.updatedAt = updatedAt;
    c.messages.push_back({"user", "hello", updatedAt});
    c.messages.push_back({"assistant", "hi there", updatedAt});
    return c;
}

} // namespace

// ---------------------------------------------------------------------------------------
// Pure JSON transforms — no filesystem
// ---------------------------------------------------------------------------------------

TEST(LocalHistoryStoreTransform, ConversationRoundTripsThroughVar) {
    auto original = makeConversation("abc-123", "My Patch Chat", "2026-08-01T12:00:00.000Z");

    auto v = LocalHistoryStore::conversationToVar(original);
    LocalConversation parsed;
    ASSERT_TRUE(LocalHistoryStore::conversationFromVar(v, parsed));

    EXPECT_EQ(parsed.id, "abc-123");
    EXPECT_EQ(parsed.title, "My Patch Chat");
    EXPECT_EQ(parsed.createdAt, "2026-08-01T12:00:00.000Z");
    EXPECT_EQ(parsed.updatedAt, "2026-08-01T12:00:00.000Z");
    ASSERT_EQ(parsed.messages.size(), 2u);
    EXPECT_EQ(parsed.messages[0].role, "user");
    EXPECT_EQ(parsed.messages[0].content, "hello");
    EXPECT_EQ(parsed.messages[1].role, "assistant");
    EXPECT_EQ(parsed.messages[1].content, "hi there");
}

TEST(LocalHistoryStoreTransform, ConversationFromVarRejectsNonObject) {
    LocalConversation out;
    EXPECT_FALSE(LocalHistoryStore::conversationFromVar(juce::var(), out));
    EXPECT_FALSE(LocalHistoryStore::conversationFromVar(juce::var(42), out));
    EXPECT_FALSE(LocalHistoryStore::conversationFromVar(juce::JSON::parse("{ not json"), out));
}

TEST(LocalHistoryStoreTransform, ConversationFromVarRejectsMissingOrEmptyId) {
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("title", "No id here");
    LocalConversation out;
    EXPECT_FALSE(LocalHistoryStore::conversationFromVar(juce::var(obj.get()), out));

    obj->setProperty("id", "");
    EXPECT_FALSE(LocalHistoryStore::conversationFromVar(juce::var(obj.get()), out));
}

TEST(LocalHistoryStoreTransform, SummaryFromVarExtractsHeaderFieldsOnly) {
    auto conversation = makeConversation("id-1", "Title", "2026-08-01T00:00:00.000Z");
    auto v = LocalHistoryStore::conversationToVar(conversation);

    LocalConversationSummary summary;
    ASSERT_TRUE(LocalHistoryStore::summaryFromVar(v, summary));
    EXPECT_EQ(summary.id, "id-1");
    EXPECT_EQ(summary.title, "Title");
    EXPECT_EQ(summary.updatedAt, "2026-08-01T00:00:00.000Z");
}

TEST(LocalHistoryStoreTransform, SummaryFromVarRejectsMissingId) {
    juce::DynamicObject::Ptr obj = new juce::DynamicObject();
    obj->setProperty("title", "No id");
    LocalConversationSummary out;
    EXPECT_FALSE(LocalHistoryStore::summaryFromVar(juce::var(obj.get()), out));
}

// ---------------------------------------------------------------------------------------
// Persistence
// ---------------------------------------------------------------------------------------

class LocalHistoryStorePersistence : public ::testing::Test {
protected:
    void SetUp() override {
        dir = synth::userSettingsRootDirectory().getChildFile("agentsynth-history-tests");
        dir.deleteRecursively();
        dir.createDirectory();
    }

    void TearDown() override { dir.deleteRecursively(); }

    juce::File dir;
};

TEST_F(LocalHistoryStorePersistence, SaveThenGetRoundTrips) {
    auto conversation = makeConversation("conv-1", "Bass Patch", isoDaysAgo(0));
    ASSERT_TRUE(LocalHistoryStore::save(dir, conversation, LocalHistoryStore::kRetainForever));

    auto file = LocalHistoryStore::fileForId(dir, "conv-1");
    EXPECT_TRUE(file.existsAsFile());

    LocalConversation loaded;
    ASSERT_TRUE(LocalHistoryStore::get(dir, "conv-1", loaded));
    EXPECT_EQ(loaded.title, "Bass Patch");
    ASSERT_EQ(loaded.messages.size(), 2u);
}

TEST_F(LocalHistoryStorePersistence, SaveRefusesEmptyId) {
    LocalConversation conversation;
    conversation.id = "";
    conversation.title = "Nothing";
    EXPECT_FALSE(LocalHistoryStore::save(dir, conversation, LocalHistoryStore::kRetainForever));
}

TEST_F(LocalHistoryStorePersistence, GetOnMissingIdReturnsFalse) {
    LocalConversation out;
    EXPECT_FALSE(LocalHistoryStore::get(dir, "does-not-exist", out));
}

TEST_F(LocalHistoryStorePersistence, ListSortsSummariesByUpdatedAtDescending) {
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("older", "Older", isoDaysAgo(5)),
                                        LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("newer", "Newer", isoDaysAgo(0)),
                                        LocalHistoryStore::kRetainForever));

    auto list = LocalHistoryStore::list(dir);
    ASSERT_EQ(list.size(), 2u);
    EXPECT_EQ(list[0].id, "newer");
    EXPECT_EQ(list[1].id, "older");
}

TEST_F(LocalHistoryStorePersistence, ListSkipsUnreadableFiles) {
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("good", "Good", isoDaysAgo(0)),
                                        LocalHistoryStore::kRetainForever));
    dir.getChildFile("broken.json").replaceWithText("{ not json");

    auto list = LocalHistoryStore::list(dir);
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].id, "good");
}

TEST_F(LocalHistoryStorePersistence, ListOnMissingDirectoryIsEmpty) {
    auto missing = dir.getChildFile("does-not-exist");
    EXPECT_TRUE(LocalHistoryStore::list(missing).empty());
}

TEST_F(LocalHistoryStorePersistence, DeleteOneRemovesTheFile) {
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("conv-1", "T", isoDaysAgo(0)),
                                        LocalHistoryStore::kRetainForever));
    EXPECT_TRUE(LocalHistoryStore::deleteOne(dir, "conv-1"));
    EXPECT_FALSE(LocalHistoryStore::fileForId(dir, "conv-1").existsAsFile());
    EXPECT_FALSE(LocalHistoryStore::deleteOne(dir, "conv-1")) << "second delete of an already-gone id is a no-op";
}

TEST_F(LocalHistoryStorePersistence, DeleteAllRemovesEveryFileAndReturnsCount) {
    ASSERT_TRUE(
        LocalHistoryStore::save(dir, makeConversation("a", "A", isoDaysAgo(0)), LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(
        LocalHistoryStore::save(dir, makeConversation("b", "B", isoDaysAgo(0)), LocalHistoryStore::kRetainForever));

    EXPECT_EQ(LocalHistoryStore::deleteAll(dir), 2);
    EXPECT_TRUE(LocalHistoryStore::list(dir).empty());
}

// ---------------------------------------------------------------------------------------
// Retention: age-based pruning, one case per offered choice, plus "forever"
// ---------------------------------------------------------------------------------------

class LocalHistoryStoreRetention : public ::testing::TestWithParam<int> {
protected:
    void SetUp() override {
        dir = synth::userSettingsRootDirectory().getChildFile("agentsynth-history-retention-tests");
        dir.deleteRecursively();
        dir.createDirectory();
    }

    void TearDown() override { dir.deleteRecursively(); }

    juce::File dir;
};

TEST_P(LocalHistoryStoreRetention, PrunesOnlyConversationsOlderThanTheConfiguredWindow) {
    const int retentionDays = GetParam();

    // Set up both conversations with retentionDays=forever so this SETUP save doesn't itself
    // prune anything based on age yet.
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("outside-window", "Old", isoDaysAgo(retentionDays + 5)),
                                        LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("inside-window", "Recent", isoDaysAgo(retentionDays - 5)),
                                        LocalHistoryStore::kRetainForever));

    // A fresh save WITH the real retentionDays applies pruning across the whole directory.
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("trigger", "Trigger", isoDaysAgo(0)), retentionDays));

    auto ids = LocalHistoryStore::list(dir);
    std::vector<juce::String> remaining;
    for (auto& s : ids)
        remaining.push_back(s.id);

    EXPECT_EQ(std::find(remaining.begin(), remaining.end(), juce::String("outside-window")), remaining.end())
        << "conversation older than the retention window should have been pruned";
    EXPECT_NE(std::find(remaining.begin(), remaining.end(), juce::String("inside-window")), remaining.end())
        << "conversation inside the retention window should survive";
    EXPECT_NE(std::find(remaining.begin(), remaining.end(), juce::String("trigger")), remaining.end());
}

INSTANTIATE_TEST_SUITE_P(EachOfferedRetentionChoice, LocalHistoryStoreRetention, ::testing::Values(30, 90, 180, 365));

TEST_F(LocalHistoryStorePersistence, ForeverRetentionSkipsAgePruning) {
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("ancient", "Ancient", isoDaysAgo(3650)),
                                        LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("trigger", "Trigger", isoDaysAgo(0)),
                                        LocalHistoryStore::kRetainForever));

    auto list = LocalHistoryStore::list(dir);
    EXPECT_EQ(list.size(), 2u) << "kRetainForever must not age-prune even a decade-old conversation";
}

TEST_F(LocalHistoryStorePersistence, UnparseableUpdatedAtIsKeptRatherThanTreatedAsAncient) {
    LocalConversation corrupt;
    corrupt.id = "corrupt";
    corrupt.title = "Corrupt timestamp";
    corrupt.createdAt = "not-a-date";
    corrupt.updatedAt = "not-a-date";
    ASSERT_TRUE(LocalHistoryStore::save(dir, corrupt, LocalHistoryStore::kRetainForever));

    // A save with a real (short) retention window would prune anything genuinely old; the corrupt
    // timestamp must not be swept up in that.
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("trigger", "Trigger", isoDaysAgo(0)), 30));

    auto list = LocalHistoryStore::list(dir);
    bool corruptSurvived = false;
    for (auto& s : list)
        if (s.id == "corrupt")
            corruptSurvived = true;
    EXPECT_TRUE(corruptSurvived) << "an unparseable updatedAt must not be treated as infinitely old";
}

TEST_F(LocalHistoryStorePersistence, OutOfRangeRetentionValueFallsBackToDefault) {
    // A hand-edited settings value of 0 (or any value outside the offered set) must not prune
    // everything — it should behave as kDefaultRetentionDays (180) instead.
    ASSERT_TRUE(LocalHistoryStore::save(dir,
                                        makeConversation("within-default", "Within default window", isoDaysAgo(10)),
                                        LocalHistoryStore::kRetainForever));

    ASSERT_TRUE(
        LocalHistoryStore::save(dir, makeConversation("trigger", "Trigger", isoDaysAgo(0)), /*retentionDays=*/0));

    auto list = LocalHistoryStore::list(dir);
    bool survived = false;
    for (auto& s : list)
        if (s.id == "within-default")
            survived = true;
    EXPECT_TRUE(survived)
        << "an out-of-range retentionDays (0) must fall back to the 180-day default, not prune everything";
}

// ---------------------------------------------------------------------------------------
// Hard cap — independent of the retention setting
// ---------------------------------------------------------------------------------------

TEST_F(LocalHistoryStorePersistence, HardCapAppliesEvenWithForeverRetention) {
    // Write kHardCapFiles + 10 conversation files DIRECTLY to disk (bypassing save()'s own
    // pruning for setup, which would otherwise make this an O(n^2) directory scan per file and
    // blow the test time budget). Each gets a distinct, strictly increasing updatedAt so the
    // oldest ones are unambiguous.
    const int extra = 10;
    const int total = LocalHistoryStore::kHardCapFiles + extra;
    for (int i = 0; i < total; ++i) {
        auto conversation = makeConversation("item-" + juce::String(i), "T", isoDaysAgo((double)(total - i)));
        auto file = LocalHistoryStore::fileForId(dir, conversation.id);
        ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(LocalHistoryStore::conversationToVar(conversation))));
    }
    ASSERT_EQ(LocalHistoryStore::list(dir).size(), (size_t)total);

    // One real save(), with "forever" retention so age-pruning contributes nothing — only the
    // hard cap should trim the directory.
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("newest", "Newest", isoDaysAgo(0)),
                                        LocalHistoryStore::kRetainForever));

    auto list = LocalHistoryStore::list(dir);
    EXPECT_EQ(list.size(), (size_t)LocalHistoryStore::kHardCapFiles)
        << "hard cap must be enforced even though retention is 'forever'";

    // The newest item and the most-recently-updated of the pre-seeded ones must survive; the
    // very oldest pre-seeded ones must have been pruned first.
    bool newestSurvived = false, oldestSurvived = false;
    for (auto& s : list) {
        if (s.id == "newest")
            newestSurvived = true;
        if (s.id == "item-0")
            oldestSurvived = true;
    }
    EXPECT_TRUE(newestSurvived);
    EXPECT_FALSE(oldestSurvived) << "the oldest conversations should be the ones dropped by the hard cap";
}

// ---------------------------------------------------------------------------------------
// List reads the header of each file, not its messages
// ---------------------------------------------------------------------------------------

TEST(LocalHistoryStoreHead, ReadsTheHeaderFromTheStartOfASavedFile) {
    auto conversation = makeConversation("conv-1", juce::String::fromUTF8("Say \"hi\" \\ \xe2\x80\x94 done"),
                                         "2026-08-01T12:00:00.000Z");
    const auto text = juce::JSON::toString(LocalHistoryStore::conversationToVar(conversation));
    LocalConversationSummary head;
    ASSERT_TRUE(LocalHistoryStore::summaryFromHead(text.substring(0, text.indexOf("\"messages\"") + 20), head));
    EXPECT_EQ(head.id, "conv-1");
    EXPECT_EQ(head.title, conversation.title) << "escapes and non-ASCII text decode as the full parse does";
    EXPECT_EQ(head.updatedAt, "2026-08-01T12:00:00.000Z");
}

TEST(LocalHistoryStoreHead, ADecoyMessagesKeyInsideATitleDoesNotEndTheHeader) {
    auto conversation = makeConversation("conv-2", "the \"messages\": [ key", "2026-08-01T12:00:00.000Z");
    const auto text = juce::JSON::toString(LocalHistoryStore::conversationToVar(conversation));
    LocalConversationSummary head;
    ASSERT_TRUE(LocalHistoryStore::summaryFromHead(text, head));
    EXPECT_EQ(head.title, conversation.title);
    EXPECT_EQ(head.updatedAt, "2026-08-01T12:00:00.000Z");
}

TEST(LocalHistoryStoreHead, AHeadThatCannotAnswerSaysSoInsteadOfGuessing) {
    LocalConversationSummary head;
    EXPECT_FALSE(LocalHistoryStore::summaryFromHead("", head));
    EXPECT_FALSE(LocalHistoryStore::summaryFromHead("{ not json", head));
    EXPECT_FALSE(LocalHistoryStore::summaryFromHead("{\"id\": \"a\", \"title\": \"cut off in the mid", head));
    EXPECT_FALSE(LocalHistoryStore::summaryFromHead("{\"messages\": [], \"id\": \"a\"}", head))
        << "messages first: the id is not known yet";
    EXPECT_FALSE(LocalHistoryStore::summaryFromHead("{\"id\": 7, \"messages\": []}", head));
}

TEST_F(LocalHistoryStorePersistence, ListOfAThousandLongChatsMatchesTheFullParse) {
    // Long messages push each file far past the head the list reads; a very long title pushes one past it too.
    const juce::String filler("word ");
    for (int i = 0; i < 1000; ++i) {
        auto c =
            makeConversation("c" + juce::String(i),
                             i == 500 ? juce::String::repeatedString("long title ", 1200) : "Chat " + juce::String(i),
                             "2026-08-01T12:" + juce::String(i % 60).paddedLeft('0', 2) + ":00.000Z");
        for (int m = 0; m < 3; ++m)
            c.messages.push_back({"user", juce::String::repeatedString(filler, 800), c.updatedAt});
        ASSERT_TRUE(LocalHistoryStore::save(dir, c, LocalHistoryStore::kRetainForever));
    }
    const auto start = juce::Time::getMillisecondCounterHiRes();
    auto list = LocalHistoryStore::list(dir);
    std::cout << "[FRO2321] list of 1000 chats of ~12 KB took " << (juce::Time::getMillisecondCounterHiRes() - start)
              << " ms\n";
    ASSERT_EQ(list.size(), 1000u);
    bool sawLongTitle = false;
    for (const auto& s : list) {
        LocalConversation full;
        ASSERT_TRUE(LocalHistoryStore::get(dir, s.id, full));
        EXPECT_EQ(s.title, full.title);
        EXPECT_EQ(s.updatedAt, full.updatedAt);
        sawLongTitle = sawLongTitle || s.title.length() > 10000;
    }
    EXPECT_TRUE(sawLongTitle) << "a title longer than the head still lists, through the full parse";
}

// ---------------------------------------------------------------------------------------
// A chat's name, pin and project
// ---------------------------------------------------------------------------------------

namespace {
LocalConversation namedConversation() {
    auto c = makeConversation("named-1", "Acid Two-Step Psy Rush", "2026-08-01T12:00:00.000Z");
    c.titleSource = LocalHistoryStore::kTitleUser;
    c.pinned = true;
    c.projectName = "Acid Two-Step Psy Rush";
    c.projectPath = "/Users/me/Music/Acid \"Two\"-Step.agentsynth";
    return c;
}
} // namespace

TEST(LocalHistoryStoreNaming, TitleSourcePinAndProjectRoundTripThroughVar) {
    LocalConversation parsed;
    ASSERT_TRUE(
        LocalHistoryStore::conversationFromVar(LocalHistoryStore::conversationToVar(namedConversation()), parsed));
    EXPECT_EQ(parsed.titleSource, LocalHistoryStore::kTitleUser);
    EXPECT_TRUE(parsed.pinned);
    EXPECT_EQ(parsed.projectName, "Acid Two-Step Psy Rush");
    EXPECT_EQ(parsed.projectPath, namedConversation().projectPath);
}

TEST(LocalHistoryStoreNaming, AFileSavedBeforeTheFieldsExistedReadsAsAutoUnpinnedWithNoProject) {
    const auto old = juce::JSON::parse(
        R"({"id":"old","title":"First words","createdAt":"2026-08-01T12:00:00.000Z","updatedAt":"2026-08-01T12:00:00.000Z","messages":[]})");
    LocalConversation full;
    ASSERT_TRUE(LocalHistoryStore::conversationFromVar(old, full));
    LocalConversationSummary summary;
    ASSERT_TRUE(LocalHistoryStore::summaryFromVar(old, summary));
    LocalConversationSummary head;
    ASSERT_TRUE(LocalHistoryStore::summaryFromHead(
        R"({"id":"old","title":"First words","createdAt":"a","updatedAt":"b","messages":[)", head));
    for (const auto& c : {full.titleSource, summary.titleSource, head.titleSource})
        EXPECT_EQ(c, LocalHistoryStore::kTitleAuto);
    EXPECT_FALSE(full.pinned || summary.pinned || head.pinned);
    EXPECT_TRUE(full.projectName.isEmpty() && summary.projectName.isEmpty() && head.projectName.isEmpty());
}

TEST(LocalHistoryStoreNaming, TheHeaderReadFindsTheFieldsWithoutTheMessages) {
    const auto text = juce::JSON::toString(LocalHistoryStore::conversationToVar(namedConversation()));
    // Cut right after the start of the messages array: the list never reads further.
    LocalConversationSummary head;
    ASSERT_TRUE(LocalHistoryStore::summaryFromHead(text.substring(0, text.indexOf("\"messages\"") + 14), head));
    EXPECT_EQ(head.titleSource, LocalHistoryStore::kTitleUser);
    EXPECT_TRUE(head.pinned);
    EXPECT_EQ(head.projectName, "Acid Two-Step Psy Rush");
    EXPECT_EQ(head.projectPath, namedConversation().projectPath);
}

TEST_F(LocalHistoryStorePersistence, ListCarriesTheFieldsAndMatchesTheFullParse) {
    ASSERT_TRUE(LocalHistoryStore::save(dir, namedConversation(), LocalHistoryStore::kRetainForever));
    const auto list = LocalHistoryStore::list(dir);
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].titleSource, LocalHistoryStore::kTitleUser);
    EXPECT_TRUE(list[0].pinned);
    EXPECT_EQ(list[0].projectName, "Acid Two-Step Psy Rush");
}

TEST_F(LocalHistoryStorePersistence, RenameKeepsMessagesAndUpdatedAtAndMakesTheTitleTheUsers) {
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("r", "First words", "2026-08-01T12:00:00.000Z"),
                                        LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(LocalHistoryStore::rename(dir, "r", "  My bass idea  "));
    LocalConversation loaded;
    ASSERT_TRUE(LocalHistoryStore::get(dir, "r", loaded));
    EXPECT_EQ(loaded.title, "My bass idea");
    EXPECT_EQ(loaded.titleSource, LocalHistoryStore::kTitleUser);
    EXPECT_EQ(loaded.updatedAt, "2026-08-01T12:00:00.000Z") << "a rename never reorders the list";
    EXPECT_EQ(loaded.messages.size(), 2u);
    EXPECT_FALSE(LocalHistoryStore::rename(dir, "r", "   ")) << "an empty name is refused";
    EXPECT_FALSE(LocalHistoryStore::rename(dir, "missing", "x"));
}

// The guard for a title or pin going stale: what the person chose survives a save, a read back and a save again.
TEST_F(LocalHistoryStorePersistence, AUserTitleAndPinSurviveSaveRestoreAndResave) {
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("g", "First words", "2026-08-01T12:00:00.000Z"),
                                        LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(LocalHistoryStore::rename(dir, "g", "Keep this name"));
    ASSERT_TRUE(LocalHistoryStore::setPinned(dir, "g", true));
    LocalConversation restored;
    ASSERT_TRUE(LocalHistoryStore::get(dir, "g", restored));
    restored.messages.push_back({"user", "more", "2026-08-02T12:00:00.000Z"});
    restored.updatedAt = "2026-08-02T12:00:00.000Z";
    ASSERT_TRUE(LocalHistoryStore::save(dir, restored, LocalHistoryStore::kRetainForever));
    LocalConversation again;
    ASSERT_TRUE(LocalHistoryStore::get(dir, "g", again));
    EXPECT_EQ(again.title, "Keep this name");
    EXPECT_EQ(again.titleSource, LocalHistoryStore::kTitleUser);
    EXPECT_TRUE(again.pinned);
    ASSERT_TRUE(LocalHistoryStore::setPinned(dir, "g", false));
    ASSERT_TRUE(LocalHistoryStore::get(dir, "g", again));
    EXPECT_FALSE(again.pinned);
    EXPECT_EQ(again.messages.size(), 3u);
}

TEST_F(LocalHistoryStorePersistence, APinnedChatIsNotPrunedByAge) {
    auto pinned = makeConversation("pinned", "Old but pinned", isoDaysAgo(400));
    pinned.pinned = true;
    ASSERT_TRUE(LocalHistoryStore::save(dir, pinned, LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("old", "Old", isoDaysAgo(400)),
                                        LocalHistoryStore::kRetainForever));
    ASSERT_TRUE(LocalHistoryStore::save(dir, makeConversation("trigger", "New", isoDaysAgo(0)), 30));
    const auto list = LocalHistoryStore::list(dir);
    std::vector<juce::String> ids;
    for (const auto& c : list)
        ids.push_back(c.id);
    EXPECT_NE(std::find(ids.begin(), ids.end(), "pinned"), ids.end());
    EXPECT_EQ(std::find(ids.begin(), ids.end(), "old"), ids.end());
}

TEST_F(LocalHistoryStorePersistence, ACloudRowsOverlayLaysNamePinAndDeleteOverTheServersList) {
    std::vector<LocalConversationSummary> server;
    for (const char* id : {"c1", "c2", "c3"}) {
        LocalConversationSummary s;
        s.id = id;
        s.title = juce::String("Server ") + id;
        server.push_back(s);
    }
    ASSERT_TRUE(
        LocalHistoryStore::editOverlay(dir, "c1", [](LocalHistoryStore::OverlayEntry& e) { e.title = "Mine"; }));
    ASSERT_TRUE(LocalHistoryStore::editOverlay(dir, "c2", [](LocalHistoryStore::OverlayEntry& e) { e.pinned = true; }));
    ASSERT_TRUE(LocalHistoryStore::editOverlay(dir, "c3", [](LocalHistoryStore::OverlayEntry& e) { e.hidden = true; }));
    EXPECT_TRUE(LocalHistoryStore::list(dir).empty()) << "the overlay file is not a conversation";
    LocalHistoryStore::applyOverlay(server, LocalHistoryStore::loadOverlay(dir));
    ASSERT_EQ(server.size(), 2u);
    EXPECT_EQ(server[0].title, "Mine");
    EXPECT_EQ(server[0].titleSource, LocalHistoryStore::kTitleUser);
    EXPECT_TRUE(server[1].pinned);
    EXPECT_EQ(server[1].title, "Server c2");
    LocalHistoryStore::clearOverlay(dir);
    EXPECT_TRUE(LocalHistoryStore::loadOverlay(dir).empty());
}

TEST(LocalHistoryStoreSongMerge, MarksServerRowsAddsLocalOnlyOnesAndLeavesNewerServerThreadsAlone) {
    const auto record = [](const char* id, const char* cloudId, bool hasSong, const char* updated) {
        synth::LocalConversationSummary s;
        s.id = id;
        s.cloudId = cloudId;
        s.hasSong = hasSong;
        s.updatedAt = updated;
        return s;
    };
    const std::vector<synth::LocalConversationSummary> cloud{
        {"t1", "one", {}, "2026-12-01T10:00:00.000Z"},
        {"t2", "two", {}, "2026-12-03T10:00:00.000Z"},
    };
    const auto merged = synth::LocalHistoryStore::mergeSongChats(
        cloud,
        {record("a", "t1", true, "2026-12-01T10:00:05.000Z"), record("b", "t2", true, "2026-12-01T10:00:00.000Z"),
         record("c", "", true, "2026-12-02T10:00:00.000Z"), record("d", "", false, "2026-12-04T10:00:00.000Z"),
         record("e", "gone", true, "2026-12-04T10:00:00.000Z")});
    ASSERT_EQ(merged.size(), 3u);
    EXPECT_EQ(merged[0].id, "t2");
    EXPECT_TRUE(merged[0].localId.isEmpty()) << "written later elsewhere: the server's copy stands";
    EXPECT_EQ(merged[1].id, "c");
    EXPECT_TRUE(merged[1].localOnly);
    EXPECT_EQ(merged[2].id, "t1");
    EXPECT_EQ(merged[2].localId, "a");
    EXPECT_FALSE(merged[2].localOnly);
}

TEST(LocalHistoryStoreSongMerge, TheServerThreadAndSongFlagAreReadFromAFilesHead) {
    synth::LocalConversation conversation;
    conversation.id = "x";
    conversation.cloudId = "thread";
    conversation.hasSong = true;
    synth::LocalConversationSummary head;
    ASSERT_TRUE(synth::LocalHistoryStore::summaryFromHead(
        juce::JSON::toString(synth::LocalHistoryStore::conversationToVar(conversation)), head));
    EXPECT_EQ(head.cloudId, "thread");
    EXPECT_TRUE(head.hasSong);
}
