// listConversations / getConversation / deleteConversation / deleteAllConversations
#include "AuthClientTestHelpers.h"

TEST(AuthClientTest, ListConversationsSuccessParsesConversationsAndDeletionScheduledAt) {
    juce::String capturedMethod;
    juce::StringPairArray capturedHeaders;

    auto performer = [&](const juce::String& method, const juce::String& url, const juce::StringPairArray& headers,
                         const juce::String&, int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        capturedMethod = method;
        capturedHeaders = headers;
        EXPECT_EQ(url, kHost + "/v1/conversations");
        return makeStatus(200, R"({"data":{"conversations":[)"
                               R"({"id":"conv-1","title":"Bass patch","createdAt":"2026-08-01T00:00:00.000Z",)"
                               R"("updatedAt":"2026-08-02T00:00:00.000Z"},)"
                               R"({"id":"conv-2","title":null,"createdAt":"2026-08-03T00:00:00.000Z",)"
                               R"("updatedAt":"2026-08-03T00:00:00.000Z"})"
                               R"(],"deletionScheduledAt":"2026-09-01T00:00:00.000Z"}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("access-token-123", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    ASSERT_EQ(result.conversations.size(), 2u);
    EXPECT_EQ(result.conversations[0].id, juce::String("conv-1"));
    EXPECT_EQ(result.conversations[0].title, juce::String("Bass patch"));
    EXPECT_EQ(result.conversations[0].createdAt, juce::String("2026-08-01T00:00:00.000Z"));
    EXPECT_EQ(result.conversations[0].updatedAt, juce::String("2026-08-02T00:00:00.000Z"));
    EXPECT_EQ(result.conversations[1].id, juce::String("conv-2"));
    EXPECT_TRUE(result.conversations[1].title.isEmpty()); // null -> ""
    EXPECT_EQ(result.deletionScheduledAt, juce::String("2026-09-01T00:00:00.000Z"));

    EXPECT_EQ(capturedMethod, juce::String("GET"));
    EXPECT_EQ(capturedHeaders.getValue("Authorization", ""), juce::String("Bearer access-token-123"));
}

TEST(AuthClientTest, ListConversationsNullDeletionScheduledAtBecomesEmptyString) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(200, R"({"data":{"conversations":[],"deletionScheduledAt":null}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("access-token-123", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    EXPECT_TRUE(result.conversations.empty());
    EXPECT_TRUE(result.deletionScheduledAt.isEmpty());
}

TEST(AuthClientTest, ListConversationsUnauthorized) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(401, R"({"error":{"code":"UNAUTHENTICATED"}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("bad-token", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, ListConversationsMalformedJson) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(200, "not json");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("access-token-123", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, ListConversationsTransportFailure) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int,
                        const std::atomic<bool>&) -> synth::AuthClient::HttpResult { return makeTransportFailure(); };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("access-token-123", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, GetConversationSuccessParsesSummaryAndMessages) {
    juce::String capturedMethod;
    juce::StringPairArray capturedHeaders;

    auto performer = [&](const juce::String& method, const juce::String& url, const juce::StringPairArray& headers,
                         const juce::String&, int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        capturedMethod = method;
        capturedHeaders = headers;
        EXPECT_EQ(url, kHost + "/v1/conversations/conv-1");
        return makeStatus(200, R"({"data":{"conversation":{"id":"conv-1","title":"Bass patch",)"
                               R"("createdAt":"2026-08-01T00:00:00.000Z","updatedAt":"2026-08-02T00:00:00.000Z",)"
                               R"("messages":[{"role":"user","content":"make a bass patch",)"
                               R"("createdAt":"2026-08-01T00:00:01.000Z"},)"
                               R"({"role":"assistant","content":"{}","createdAt":"2026-08-01T00:00:02.000Z"}]}}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.getConversation("access-token-123", "conv-1", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    EXPECT_EQ(result.id, juce::String("conv-1"));
    EXPECT_EQ(result.title, juce::String("Bass patch"));
    EXPECT_EQ(result.createdAt, juce::String("2026-08-01T00:00:00.000Z"));
    EXPECT_EQ(result.updatedAt, juce::String("2026-08-02T00:00:00.000Z"));
    ASSERT_EQ(result.messages.size(), 2u);
    EXPECT_EQ(result.messages[0].role, juce::String("user"));
    EXPECT_EQ(result.messages[0].content, juce::String("make a bass patch"));
    EXPECT_EQ(result.messages[0].createdAt, juce::String("2026-08-01T00:00:01.000Z"));
    EXPECT_EQ(result.messages[1].role, juce::String("assistant"));

    EXPECT_EQ(capturedMethod, juce::String("GET"));
    EXPECT_EQ(capturedHeaders.getValue("Authorization", ""), juce::String("Bearer access-token-123"));
}

TEST(AuthClientTest, GetConversationNotFound) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(404, R"({"error":{"code":"NOT_FOUND"}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.getConversation("access-token-123", "no-such-id", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, GetConversationMalformedJson) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(200, "not json");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.getConversation("access-token-123", "conv-1", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, GetConversationTransportFailure) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int,
                        const std::atomic<bool>&) -> synth::AuthClient::HttpResult { return makeTransportFailure(); };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.getConversation("access-token-123", "conv-1", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, DeleteConversationSendsDeleteMethodAndBearerHeader) {
    juce::String capturedMethod;
    juce::StringPairArray capturedHeaders;

    auto performer = [&](const juce::String& method, const juce::String& url, const juce::StringPairArray& headers,
                         const juce::String&, int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        capturedMethod = method;
        capturedHeaders = headers;
        EXPECT_EQ(url, kHost + "/v1/conversations/conv-1");
        return makeStatus(200, R"({"data":{"deleted":true}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.deleteConversation("access-token-123", "conv-1", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    EXPECT_TRUE(result.deleted);
    EXPECT_EQ(capturedMethod, juce::String("DELETE"));
    EXPECT_EQ(capturedHeaders.getValue("Authorization", ""), juce::String("Bearer access-token-123"));
}

TEST(AuthClientTest, DeleteConversationMalformedJson) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(200, "not json");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.deleteConversation("access-token-123", "conv-1", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, DeleteConversationNotFound) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(404, R"({"error":{"code":"NOT_FOUND"}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.deleteConversation("access-token-123", "no-such-id", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, DeleteConversationTransportFailure) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int,
                        const std::atomic<bool>&) -> synth::AuthClient::HttpResult { return makeTransportFailure(); };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.deleteConversation("access-token-123", "conv-1", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, DeleteAllConversationsSendsDeleteMethodAndParsesDeletedCount) {
    juce::String capturedMethod;
    juce::StringPairArray capturedHeaders;

    auto performer = [&](const juce::String& method, const juce::String& url, const juce::StringPairArray& headers,
                         const juce::String&, int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        capturedMethod = method;
        capturedHeaders = headers;
        EXPECT_EQ(url, kHost + "/v1/conversations");
        return makeStatus(200, R"({"data":{"deletedCount":7}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.deleteAllConversations("access-token-123", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    EXPECT_EQ(result.deletedCount, 7);
    EXPECT_EQ(capturedMethod, juce::String("DELETE"));
    EXPECT_EQ(capturedHeaders.getValue("Authorization", ""), juce::String("Bearer access-token-123"));
}

TEST(AuthClientTest, DeleteAllConversationsMalformedJson) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        return makeStatus(200, "not json");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.deleteAllConversations("access-token-123", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, DeleteAllConversationsTransportFailure) {
    auto performer = [](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                        int,
                        const std::atomic<bool>&) -> synth::AuthClient::HttpResult { return makeTransportFailure(); };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.deleteAllConversations("access-token-123", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, ListConversationsFollowsNextCursorUntilNull) {
    std::vector<juce::String> urls;
    auto performer = [&](const juce::String&, const juce::String& url, const juce::StringPairArray&,
                         const juce::String&, int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        urls.push_back(url);
        if (!url.contains("cursor="))
            return makeStatus(200,
                              R"({"data":{"conversations":[{"id":"c1","title":"A","createdAt":"x","updatedAt":"x"}],)"
                              R"("deletionScheduledAt":"2026-09-01T00:00:00.000Z","nextCursor":"cur 1+/="}})");
        if (url.endsWith("cursor=cur%201%2B%2F%3D"))
            return makeStatus(200,
                              R"({"data":{"conversations":[{"id":"c2","title":"B","createdAt":"x","updatedAt":"x"}],)"
                              R"("deletionScheduledAt":null,"nextCursor":null}})");
        ADD_FAILURE() << "unexpected url " << url;
        return makeStatus(400, "{}");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("t", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    ASSERT_EQ(result.conversations.size(), 2u);
    EXPECT_EQ(result.conversations[0].id, juce::String("c1"));
    EXPECT_EQ(result.conversations[1].id, juce::String("c2"));
    EXPECT_EQ(result.deletionScheduledAt, juce::String("2026-09-01T00:00:00.000Z")); // first page's, not overwritten
    EXPECT_EQ(urls.size(), 2u);
}

TEST(AuthClientTest, ListConversationsStopsWhenTheServerRepeatsACursor) {
    int calls = 0;
    auto performer = [&](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                         int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        ++calls;
        return makeStatus(200, R"({"data":{"conversations":[],"deletionScheduledAt":null,"nextCursor":"same"}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("t", kNeverCancelled);

    EXPECT_TRUE(result.ok);
    EXPECT_EQ(calls, 2);
}

TEST(AuthClientTest, ListConversationsLaterPageFailureFailsTheWholeList) {
    auto performer = [](const juce::String&, const juce::String& url, const juce::StringPairArray&, const juce::String&,
                        int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        if (!url.contains("cursor="))
            return makeStatus(200,
                              R"({"data":{"conversations":[{"id":"c1","title":"A","createdAt":"x","updatedAt":"x"}],)"
                              R"("deletionScheduledAt":null,"nextCursor":"n"}})");
        return makeStatus(400, R"({"error":{"code":"BAD_CURSOR"}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.listConversations("t", kNeverCancelled);

    EXPECT_FALSE(result.ok);
    EXPECT_TRUE(result.conversations.empty());
    EXPECT_TRUE(result.transportError.isNotEmpty());
}

TEST(AuthClientTest, GetConversationFollowsNextMessagesCursorUntilNull) {
    std::vector<juce::String> urls;
    auto performer = [&](const juce::String&, const juce::String& url, const juce::StringPairArray&,
                         const juce::String&, int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        urls.push_back(url);
        if (!url.contains("cursor="))
            return makeStatus(200,
                              R"({"data":{"conversation":{"id":"c1","title":"T","createdAt":"a","updatedAt":"b",)"
                              R"("messages":[{"role":"user","content":"one","createdAt":"1"},)"
                              R"({"role":"assistant","content":"two","createdAt":"2"}],"nextMessagesCursor":"m1"}}})");
        return makeStatus(200, R"({"data":{"conversation":{"id":"c1","title":"T","createdAt":"a","updatedAt":"b",)"
                               R"("messages":[{"role":"user","content":"three","createdAt":"3"}],)"
                               R"("nextMessagesCursor":null}}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.getConversation("t", "c1", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    ASSERT_EQ(result.messages.size(), 3u);
    EXPECT_EQ(result.messages[0].content, juce::String("one"));
    EXPECT_EQ(result.messages[2].content, juce::String("three"));
    EXPECT_EQ(result.title, juce::String("T"));
    ASSERT_EQ(urls.size(), 2u);
    EXPECT_TRUE(urls[1].endsWith("/v1/conversations/c1?cursor=m1"));
}

TEST(AuthClientTest, GetConversationWithoutCursorFieldIsOnePage) {
    int calls = 0;
    auto performer = [&](const juce::String&, const juce::String&, const juce::StringPairArray&, const juce::String&,
                         int, const std::atomic<bool>&) -> synth::AuthClient::HttpResult {
        ++calls;
        return makeStatus(200, R"({"data":{"conversation":{"id":"c1","title":"T","createdAt":"a","updatedAt":"b",)"
                               R"("messages":[{"role":"user","content":"hi","createdAt":"1"}]}}})");
    };

    synth::AuthClient client{kHost, kClientId, performer};
    const auto result = client.getConversation("t", "c1", kNeverCancelled);

    ASSERT_TRUE(result.ok);
    EXPECT_EQ(result.messages.size(), 1u);
    EXPECT_EQ(calls, 1);
}
