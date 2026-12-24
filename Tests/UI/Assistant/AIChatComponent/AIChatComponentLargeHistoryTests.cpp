// AIChatComponentLargeHistoryTests.cpp
// (The History click's own speed, with a cloud source that never answers, is at the end.)
// A long history opens as fast as a short one: the history list builds only the rows in view, and a restored chat
// builds bubbles for its newest messages only (older ones when the view reaches the top). The click and key tests go
// through the list's own row path, never straight to restoreConversation().

#include "../../../TestWait.h"
#include "AIChatComponentSignInRig.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/ChatHistoryPicker.h"
#include "UI/Assistant/AIChatComponent/SelectableChatText.h"
#include <chrono>
#include <iostream>

namespace {

using synth::ConversationHistorySource;
using synth::LocalConversation;
using synth::LocalConversationSummary;

class BigHistorySource : public ConversationHistorySource {
public:
    std::vector<LocalConversationSummary> conversationsToList;
    LocalConversation conversationToReturn;
    std::vector<juce::String> requestedIds;

    void list(std::function<void(ListResult)> callback) override {
        ListResult result;
        result.ok = true;
        result.conversations = conversationsToList;
        if (callback)
            callback(std::move(result));
    }
    void get(const juce::String& id, std::function<void(bool, LocalConversation)> callback) override {
        requestedIds.push_back(id);
        if (callback)
            callback(true, conversationToReturn);
    }
    void deleteAll(std::function<void(bool, int)> callback) override {
        if (callback)
            callback(true, 0);
    }
};

void configureLargeHistoryProps(juce::ApplicationProperties& props) {
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
}

std::vector<LocalConversationSummary> manyChats(int count) {
    std::vector<LocalConversationSummary> list;
    for (int i = 0; i < count; ++i) {
        LocalConversationSummary s;
        s.id = "chat-" + juce::String(i);
        s.title = "Chat " + juce::String(i);
        s.createdAt = s.updatedAt = "2026-11-20T12:00:00.000Z";
        list.push_back(s);
    }
    return list;
}

LocalConversation longChat(int messageCount) {
    LocalConversation c;
    c.id = "long";
    c.title = "Long";
    c.createdAt = c.updatedAt = "2026-11-20T12:00:00.000Z";
    for (int n = 1; n <= messageCount; ++n)
        c.messages.push_back(
            {n % 2 ? "user" : "assistant", "Message number " + juce::String(n) + " end", "2026-11-20T12:00:00.000Z"});
    return c;
}

int bubblesIn(synth::AIChatComponent& chat) { return chat.getBuiltBubbleCountForTesting(); }

// A cloud source that never answers on its own: list() keeps the callback until answer() is called.
class StalledCloudSource : public ConversationHistorySource {
public:
    std::function<void(ListResult)> pending;
    int listCalls = 0;
    std::vector<juce::String> requestedIds;

    void list(std::function<void(ListResult)> callback) override {
        ++listCalls;
        pending = std::move(callback);
    }
    void answer(bool ok, std::vector<LocalConversationSummary> chats, const juce::String& deletionDate = {}) {
        ListResult result;
        result.ok = ok;
        result.conversations = std::move(chats);
        result.deletionScheduledAt = deletionDate;
        auto callback = std::move(pending);
        pending = nullptr;
        if (callback)
            callback(std::move(result));
    }
    void get(const juce::String& id, std::function<void(bool, LocalConversation)> callback) override {
        requestedIds.push_back(id);
        if (callback)
            callback(true, LocalConversation{});
    }
    void deleteAll(std::function<void(bool, int)> callback) override {
        if (callback)
            callback(true, 0);
    }
};

class OpensAtOnceLocalSource : public ConversationHistorySource {
public:
    std::vector<LocalConversationSummary> chats;
    void list(std::function<void(ListResult)> callback) override {
        ListResult result;
        result.ok = true;
        result.conversations = chats;
        if (callback)
            callback(std::move(result));
    }
    void get(const juce::String&, std::function<void(bool, LocalConversation)> callback) override {
        if (callback)
            callback(true, LocalConversation{});
    }
    void deleteAll(std::function<void(bool, int)> callback) override {
        if (callback)
            callback(true, 0);
    }
};

LocalConversationSummary makeChat(const juce::String& id, const juce::String& title) {
    return {id, title, "2026-11-20T12:00:00.000Z", "2026-11-20T12:00:00.000Z"};
}

void configureOpensAtOnceProps(juce::ApplicationProperties& props) {
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
}

juce::Label* downgradeLabel(synth::AIChatComponent& chat) {
    for (auto* child : chat.getChildren())
        if (auto* label = dynamic_cast<juce::Label*>(child))
            if (label->getText().contains("lapsed"))
                return label;
    return nullptr;
}

// A chat component signed in on `plan` whose History sources are `local` and `cloud`.
struct HistoryRig {
    AudioEngine engine;
    synth::AIIntegrationService service{engine.getGraph()};
    juce::ApplicationProperties props;
    std::unique_ptr<synth::AIChatComponent> chat;
    std::unique_ptr<synth::AccountService> account;
    OpensAtOnceLocalSource* local = nullptr;
    StalledCloudSource* cloud = nullptr;

    void build(const juce::String& plan) {
        service.setProvider(std::make_unique<MockChatProvider>());
        configureOpensAtOnceProps(props);
        chat = std::make_unique<synth::AIChatComponent>(service, props);
        chat->setSize(400, 600);
        auto tokens = std::make_unique<synth::InMemoryTokenStore>();
        tokens->save("stored-refresh-token");
        account = std::make_unique<synth::AccountService>(
            "http://mock-host:8787", ai_chat_sign_in::makeSignInPerformer(plan), std::move(tokens));
        chat->setAccountService(account.get());
        ai_chat_sign_in::signInWithPlan(*account, plan);
        auto localOwned = std::make_unique<OpensAtOnceLocalSource>();
        auto cloudOwned = std::make_unique<StalledCloudSource>();
        local = localOwned.get();
        cloud = cloudOwned.get();
        local->chats = {chat_("local-1", "Local chat one"), chat_("local-2", "Local chat two")};
        chat->setHistorySourcesForTesting(std::move(localOwned), std::move(cloudOwned));
    }
    ~HistoryRig() {
        if (chat != nullptr)
            chat->setAccountService(nullptr);
    }
    static LocalConversationSummary chat_(const juce::String& id, const juce::String& title) {
        return makeChat(id, title);
    }
};

} // namespace

TEST_F(AIChatComponentTest, HistoryListWithAThousandChatsBuildsOnlyTheRowsInView) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());
    juce::ApplicationProperties props;
    configureLargeHistoryProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    auto local = std::make_unique<BigHistorySource>();
    local->conversationsToList = manyChats(1000);
    chat.setHistorySourcesForTesting(std::move(local), nullptr);

    const auto start = std::chrono::steady_clock::now();
    chat.simulateHistoryButtonClick();
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << "[FRO2321] history list of 1000 chats opened in " << ms << " ms\n";

    auto* list = chat.historyListForTesting();
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(synth::chat_history::listedCountForTest(*list), 1000);
    EXPECT_LE(synth::chat_history::builtRowCountForTest(*list), 30) << "rows are built for the view, not the list";
    EXPECT_LE(synth::chat_history::heightForTest(*list), 420) << "the list window is capped and scrolls";
    const auto titles = synth::chat_history::visibleTitlesForTest(*list);
    ASSERT_FALSE(titles.empty());
    EXPECT_EQ(titles.front(), "Chat 0");
    EXPECT_EQ(synth::chat_history::visibleDatesForTest(*list).front(), "20 Nov 2026");
}

TEST_F(AIChatComponentTest, HistoryListWithNoChatsSaysSo) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());
    juce::ApplicationProperties props;
    configureLargeHistoryProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);
    chat.setHistorySourcesForTesting(std::make_unique<BigHistorySource>(), nullptr);

    chat.simulateHistoryButtonClick();
    auto* list = chat.historyListForTesting();
    ASSERT_NE(list, nullptr);
    const auto titles = synth::chat_history::visibleTitlesForTest(*list);
    ASSERT_EQ(titles.size(), 1u);
    EXPECT_EQ(titles[0], "No saved conversations");
    // The empty-state line is not a chat: choosing it opens nothing.
    synth::chat_history::chooseRowForTest(*list, 0);
    EXPECT_TRUE(synth::test::flushMessageQueue());
    EXPECT_EQ(chat.getMessageCountForTesting(), 0u);
}

TEST_F(AIChatComponentTest, ArrowAndReturnInTheHistoryListOpenThatOneChat) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());
    juce::ApplicationProperties props;
    configureLargeHistoryProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    auto local = std::make_unique<BigHistorySource>();
    local->conversationsToList = manyChats(1000);
    local->conversationToReturn = longChat(2);
    auto* localPtr = local.get();
    chat.setHistorySourcesForTesting(std::move(local), nullptr);

    chat.simulateHistoryButtonClick();
    auto* list = chat.historyListForTesting();
    ASSERT_NE(list, nullptr);
    EXPECT_TRUE(synth::chat_history::sendKeyForTest(*list, juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_TRUE(synth::chat_history::sendKeyForTest(*list, juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_TRUE(synth::chat_history::sendKeyForTest(*list, juce::KeyPress(juce::KeyPress::returnKey)));

    synth::test::waitUntil([&] { return chat.getMessageCountForTesting() >= 2; });
    ASSERT_EQ(localPtr->requestedIds.size(), 1u);
    EXPECT_EQ(localPtr->requestedIds[0], "chat-2") << "Down twice from the first row, Return: the third chat";
    EXPECT_EQ(chat.getMessageCountForTesting(), 2u);
}

TEST_F(AIChatComponentTest, ClickingAHistoryRowOpensThatChatOnly) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());
    juce::ApplicationProperties props;
    configureLargeHistoryProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    auto local = std::make_unique<BigHistorySource>();
    local->conversationsToList = manyChats(1000);
    local->conversationToReturn = longChat(2);
    auto* localPtr = local.get();
    chat.setHistorySourcesForTesting(std::move(local), nullptr);

    chat.simulateHistoryButtonClick();
    auto* list = chat.historyListForTesting();
    ASSERT_NE(list, nullptr);
    synth::chat_history::chooseRowForTest(*list, 7);

    synth::test::waitUntil([&] { return chat.getMessageCountForTesting() >= 2; });
    ASSERT_EQ(localPtr->requestedIds.size(), 1u) << "one chat is loaded, not the list";
    EXPECT_EQ(localPtr->requestedIds[0], "chat-7");
}

TEST_F(AIChatComponentTest, RestoringAFiveHundredMessageChatBuildsOnlyTheNewestBubbles) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());
    juce::ApplicationProperties props;
    configureLargeHistoryProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    auto local = std::make_unique<BigHistorySource>();
    local->conversationToReturn = longChat(500);
    chat.setHistorySourcesForTesting(std::move(local), nullptr);

    const auto start = std::chrono::steady_clock::now();
    chat.simulateRestoreConversationForTesting("long", /*isCloud=*/false);
    synth::test::waitUntil([&] { return chat.getMessageCountForTesting() >= 500; });
    const auto ms = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    std::cout << "[FRO2321] restore of 500 messages took " << ms << " ms, bubbles built: " << bubblesIn(chat) << "\n";

    EXPECT_EQ(chat.getMessageCountForTesting(), 500u) << "the data keeps every turn";
    EXPECT_LE(bubblesIn(chat), 40);
    auto* messageList = findMessageList(chat);
    ASSERT_NE(messageList, nullptr);
    EXPECT_NE(findDescendantWithText<synth::SelectableChatText>(messageList, "Message number 500 end"), nullptr);
    EXPECT_EQ(findDescendantWithText<synth::SelectableChatText>(messageList, "Message number 1 end"), nullptr);
    // The model gets every turn back, whatever is on screen.
    ASSERT_GT(service.getHistory().size(), 2u);
    EXPECT_EQ(service.getHistory().back().content, "Message number 500 end");
}

TEST_F(AIChatComponentTest, ScrollingToTheTopOfARestoredChatBuildsOlderBubblesAndKeepsTheView) {
    AudioEngine engine;
    synth::AIIntegrationService service(engine.getGraph());
    service.setProvider(std::make_unique<MockChatProvider>());
    juce::ApplicationProperties props;
    configureLargeHistoryProps(props);
    synth::AIChatComponent chat(service, props);
    chat.setSize(400, 600);

    auto local = std::make_unique<BigHistorySource>();
    local->conversationToReturn = longChat(500);
    chat.setHistorySourcesForTesting(std::move(local), nullptr);
    chat.simulateRestoreConversationForTesting("long", /*isCloud=*/false);
    synth::test::waitUntil([&] { return chat.getMessageCountForTesting() >= 500; });
    ASSERT_LE(bubblesIn(chat), 40);
    synth::test::flushMessageQueue();
    ASSERT_EQ(chat.getFirstBuiltMessageForTesting(), 460u) << "a restore must not load older messages by itself";

    chat.scrollMessagesToForTesting(0);
    synth::test::waitUntil([&] { return bubblesIn(chat) > 40; });
    EXPECT_EQ(bubblesIn(chat), 80);
    EXPECT_EQ(chat.getFirstBuiltMessageForTesting(), 420u);
    EXPECT_GT(chat.getMessageViewTopForTesting(), 0) << "the view stays on the message it was on, not the new top";

    // Scrolling to the top again, over and over, reaches the very first message.
    for (int i = 0; i < 20 && chat.getFirstBuiltMessageForTesting() > 0; ++i) {
        const auto before = chat.getFirstBuiltMessageForTesting();
        chat.scrollMessagesToForTesting(0);
        synth::test::waitUntil([&] { return chat.getFirstBuiltMessageForTesting() < before; });
    }
    EXPECT_EQ(chat.getFirstBuiltMessageForTesting(), 0u);
    EXPECT_EQ(bubblesIn(chat), 500);
    EXPECT_NE(findDescendantWithText<synth::SelectableChatText>(findMessageList(chat), "Message number 1 end"),
              nullptr);
}

// ---- The History list opens at once ----
// A cloud source that answers only when the test says so is how a slow or dead network looks to the click.

TEST_F(AIChatComponentTest, HistoryOpensWithLocalRowsWhileTheCloudAnswerNeverComesFree) {
    HistoryRig rig;
    rig.build("free");

    rig.chat->simulateHistoryButtonClick();

    // No pump, no wait: the list is on screen the moment the click returns.
    auto* list = rig.chat->historyListForTesting();
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(synth::chat_history::visibleTitlesForTest(*list),
              (std::vector<juce::String>{"Local chat one", "Local chat two"}));
    EXPECT_EQ(rig.cloud->listCalls, 1) << "the cloud call still runs, in the background, for the deletion date";
    EXPECT_EQ(downgradeLabel(*rig.chat), nullptr) << "no notice before the date is known";

    // The answer arrives later: the notice appears, the list stays on the local rows.
    rig.cloud->answer(true, {makeChat("cloud-1", "Cloud chat")}, "2026-09-15T00:00:00.000Z");
    synth::test::waitUntil([&] { return downgradeLabel(*rig.chat) != nullptr; });
    ASSERT_NE(downgradeLabel(*rig.chat), nullptr);
    EXPECT_TRUE(downgradeLabel(*rig.chat)->getText().contains("2026"));
    EXPECT_FALSE(rig.chat->lastHistoryPopupWasCloudForTesting());
    EXPECT_EQ(synth::chat_history::visibleTitlesForTest(*list).size(), 2u);
}

TEST_F(AIChatComponentTest, HistoryOpensWithLocalRowsThenProCloudRowsReplaceThem) {
    HistoryRig rig;
    rig.build("pro");

    rig.chat->simulateHistoryButtonClick();
    auto* list = rig.chat->historyListForTesting();
    ASSERT_NE(list, nullptr);
    EXPECT_EQ(synth::chat_history::visibleTitlesForTest(*list).size(), 2u) << "local rows at once";
    EXPECT_FALSE(rig.chat->lastHistoryPopupWasCloudForTesting());

    rig.cloud->answer(
        true, {makeChat("cloud-1", "Cloud one"), makeChat("cloud-2", "Cloud two"), makeChat("cloud-3", "Cloud three")});
    synth::test::waitUntil([&] { return rig.chat->lastHistoryPopupWasCloudForTesting(); });

    ASSERT_NE(rig.chat->historyListForTesting(), nullptr);
    EXPECT_EQ(rig.chat->historyListForTesting(), list) << "the open list is refilled, not rebuilt";
    EXPECT_EQ(synth::chat_history::visibleTitlesForTest(*list),
              (std::vector<juce::String>{"Cloud one", "Cloud two", "Cloud three"}));
    // A row of the refilled list opens from the cloud, with the cloud's id.
    synth::chat_history::chooseRowForTest(*list, 1);
    synth::test::waitUntil([&] { return !rig.cloud->requestedIds.empty(); });
    ASSERT_EQ(rig.cloud->requestedIds.size(), 1u);
    EXPECT_EQ(rig.cloud->requestedIds[0], "cloud-2");
}

TEST_F(AIChatComponentTest, ProHistoryShowsTheLastCloudListAtOnceOnTheNextClick) {
    HistoryRig rig;
    rig.build("pro");
    rig.chat->simulateHistoryButtonClick();
    rig.cloud->answer(true, {makeChat("cloud-1", "Cloud one")});
    synth::test::waitUntil([&] { return rig.chat->lastHistoryPopupWasCloudForTesting(); });

    rig.chat->simulateHistoryButtonClick(); // the new call stalls
    auto* list = rig.chat->historyListForTesting();
    ASSERT_NE(list, nullptr);
    EXPECT_TRUE(rig.chat->lastHistoryPopupWasCloudForTesting());
    EXPECT_EQ(synth::chat_history::visibleTitlesForTest(*list), (std::vector<juce::String>{"Cloud one"}));
    EXPECT_EQ(rig.cloud->listCalls, 2);
}

TEST_F(AIChatComponentTest, AFailedCloudAnswerKeepsTheRowsAlreadyShown) {
    HistoryRig rig;
    rig.build("pro");
    rig.chat->simulateHistoryButtonClick();
    auto* list = rig.chat->historyListForTesting();
    ASSERT_NE(list, nullptr);

    rig.cloud->answer(false, {});
    synth::test::flushMessageQueue();
    EXPECT_EQ(synth::chat_history::visibleTitlesForTest(*list).size(), 2u)
        << "an offline Pro account still sees its chats";
    EXPECT_FALSE(rig.chat->lastHistoryPopupWasCloudForTesting());
}

// The click's cost must not grow with the number of saved chats: with the cloud call stalled, the list from real files
// on disk opens in about the same time for N and 4N chats (only the rows in view are built).
TEST_F(AIChatComponentTest, HistoryClickTimeDoesNotGrowWithSavedChatsAtFourN) {
    HistoryRig rig;
    rig.build("free");
    auto dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                   .getChildFile("AIChatComponentTest_HistoryScale_" + juce::Uuid().toString());
    dir.deleteRecursively();
    ASSERT_TRUE(dir.createDirectory().wasOk());
    rig.chat->setHistorySourcesForTesting(nullptr, std::make_unique<StalledCloudSource>());
    rig.chat->setLocalHistoryDirectoryForTesting(dir);

    auto fill = [&](int count) {
        for (int i = (int)synth::LocalHistoryStore::list(dir).size(); i < count; ++i) {
            LocalConversation c;
            c.id = "chat-" + juce::String(i);
            c.title = "Chat " + juce::String(i);
            c.createdAt = c.updatedAt = "2026-11-20T12:00:00.000Z";
            c.messages.push_back({"user", "hello " + juce::String(i), c.updatedAt});
            c.messages.push_back({"assistant", "answer " + juce::String(i), c.updatedAt});
            // Written straight to disk: save() looks through the whole folder each time to prune it.
            ASSERT_TRUE(synth::LocalHistoryStore::fileForId(dir, c.id).replaceWithText(
                juce::JSON::toString(synth::LocalHistoryStore::conversationToVar(c))));
        }
    };
    auto clickMs = [&] {
        const auto start = std::chrono::steady_clock::now();
        rig.chat->simulateHistoryButtonClick();
        return std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - start).count();
    };

    constexpr int kN = 500;
    fill(kN);
    clickMs(); // warm
    const double msN = clickMs();
    ASSERT_EQ(synth::chat_history::listedCountForTest(*rig.chat->historyListForTesting()), kN);

    fill(4 * kN);
    clickMs();
    const double ms4N = clickMs();
    auto* list = rig.chat->historyListForTesting();
    ASSERT_NE(list, nullptr);
    std::cout << "[FRO2515] History click with " << kN << " chats: " << msN << " ms, with " << 4 * kN << ": " << ms4N
              << " ms\n";
    EXPECT_EQ(synth::chat_history::listedCountForTest(*list), 4 * kN);
    EXPECT_LE(synth::chat_history::builtRowCountForTest(*list), 30);
    EXPECT_LT(ms4N, 1000.0) << "the click answers within a second however many chats are saved";
    dir.deleteRecursively();
}
