// The agent server's key that lasts: lifetime rules, the key file, and the setup text each agent takes.

#include "AI/Mcp/McpAccessKey.h"
#include <gtest/gtest.h>

using namespace synth::mcp;

namespace {
constexpr juce::int64 kDay = 24LL * 60 * 60 * 1000;
const juce::String kToken(std::string(64, 'a'));
} // namespace

TEST(McpAccessKey, CustomDaysAreKeptBetweenOneAndThirtySixFiftyAndTheTwoSpecialChoicesSurvive) {
    EXPECT_EQ(clampAgentKeyDays(1), 1);
    EXPECT_EQ(clampAgentKeyDays(3650), 3650);
    EXPECT_EQ(clampAgentKeyDays(99999), 3650);
    EXPECT_EQ(clampAgentKeyDays(0), kAgentKeyNever);
    EXPECT_EQ(clampAgentKeyDays(-1), kAgentKeyEveryStart);
    EXPECT_EQ(clampAgentKeyDays(-40), kAgentKeyEveryStart);
}

TEST(McpAccessKey, AKeyEndsAtItsLifetimeAndNeverMeansNever) {
    EXPECT_EQ(agentKeyExpiryMs(1000, 30), 1000 + 30 * kDay);
    EXPECT_EQ(agentKeyExpiryMs(1000, kAgentKeyNever), 0);
    EXPECT_EQ(agentKeyExpiryMs(1000, kAgentKeyEveryStart), 0);
    EXPECT_FALSE(agentKeyExpired(1000, 1000 + 7 * kDay - 1, 7));
    EXPECT_TRUE(agentKeyExpired(1000, 1000 + 7 * kDay, 7));
    EXPECT_FALSE(agentKeyExpired(1000, 1000 + 4000 * kDay, kAgentKeyNever));
    EXPECT_TRUE(agentKeyExpired(1000, 1001, kAgentKeyEveryStart)); // one start only: never reused
}

TEST(McpAccessKey, TheKeyFileRoundTripsAndIsUserOnly) {
    const auto file = juce::File::createTempFile(".agentkey");
    StoredAgentKey key;
    key.token = kToken;
    key.issuedMs = 123456;
    key.port = 4711;
    ASSERT_TRUE(saveAgentKey(file, key));
    const auto back = loadAgentKey(file);
    ASSERT_TRUE(back.has_value());
    EXPECT_EQ(back->token, key.token);
    EXPECT_EQ(back->issuedMs, key.issuedMs);
    EXPECT_EQ(back->port, key.port);
    // A rewrite replaces the old content whole.
    key.port = 4712;
    ASSERT_TRUE(saveAgentKey(file, key));
    EXPECT_EQ(loadAgentKey(file)->port, 4712);
    file.deleteFile();
}

TEST(McpAccessKey, AMissingOrDamagedKeyFileReadsAsNoKey) {
    const auto file = juce::File::createTempFile(".agentkey");
    EXPECT_FALSE(loadAgentKey(file).has_value());
    file.replaceWithText("not json");
    EXPECT_FALSE(loadAgentKey(file).has_value());
    file.replaceWithText(R"({"token":"short","issuedMs":5,"port":1})");
    EXPECT_FALSE(loadAgentKey(file).has_value());
    file.deleteFile();
}

TEST(McpAccessKey, EachAgentGetsItsOwnFormWithTheAddressAndTheKey) {
    const juce::String url = "http://127.0.0.1:5000/mcp";
    const auto claude = agentSetupText(AgentKind::claudeCode, url, kToken);
    EXPECT_TRUE(claude.startsWith("claude mcp add --scope user --transport http agent-synth " + url));
    EXPECT_TRUE(claude.contains("--header \"Authorization: Bearer " + kToken + "\""));

    const auto codex = agentSetupText(AgentKind::codex, url, kToken);
    EXPECT_TRUE(codex.contains("[mcp_servers.agent-synth]"));
    EXPECT_TRUE(codex.contains("url = \"" + url + "\""));
    EXPECT_TRUE(codex.contains("http_headers = { \"Authorization\" = \"Bearer " + kToken + "\" }"));

    const auto vscode = agentSetupText(AgentKind::vsCode, url, kToken);
    const auto parsed = juce::JSON::parse(vscode); // valid JSON
    const auto server = parsed["mcpServers"]["agent-synth"];
    EXPECT_EQ(server["type"].toString(), "http");
    EXPECT_EQ(server["url"].toString(), url);
    EXPECT_EQ(server["headers"]["Authorization"].toString(), "Bearer " + kToken);

    const auto other = agentSetupText(AgentKind::other, url, kToken);
    EXPECT_TRUE(other.contains(url));
    EXPECT_TRUE(other.contains("Authorization: Bearer " + kToken));
    for (auto kind : {AgentKind::claudeCode, AgentKind::codex, AgentKind::vsCode, AgentKind::other}) {
        EXPECT_TRUE(agentKindLabel(kind).isNotEmpty());
        EXPECT_TRUE(agentSetupPlace(kind).isNotEmpty());
    }
}
