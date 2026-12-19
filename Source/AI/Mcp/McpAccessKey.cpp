// Concern: the agent server's persisted key -- its expiry rules, the user-only file it lives in, and the setup text
// for each agent. No sockets and no UI here, so every rule is a plain unit test.

#include "AI/Mcp/McpAccessKey.h"
#include "UserSettings.h"
#if JUCE_MAC || JUCE_LINUX
#include <fcntl.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace synth::mcp {

namespace {
constexpr juce::int64 kMsPerDay = 24LL * 60 * 60 * 1000;
} // namespace

int clampAgentKeyDays(int days) {
    if (days <= kAgentKeyEveryStart)
        return kAgentKeyEveryStart;
    return juce::jmin(days, kAgentKeyMaxDays);
}

juce::int64 agentKeyExpiryMs(juce::int64 issuedMs, int lifetimeDays) {
    const int days = clampAgentKeyDays(lifetimeDays);
    return days > 0 ? issuedMs + days * kMsPerDay : 0;
}

bool agentKeyExpired(juce::int64 issuedMs, juce::int64 nowMs, int lifetimeDays) {
    if (clampAgentKeyDays(lifetimeDays) == kAgentKeyEveryStart)
        return true; // a key that lasts one start is never reused
    const auto expiry = agentKeyExpiryMs(issuedMs, lifetimeDays);
    return expiry > 0 && nowMs >= expiry;
}

juce::File defaultAgentKeyFile() { return synth::userSettingsRootDirectory().getChildFile("agent-server-key.json"); }

std::optional<StoredAgentKey> loadAgentKey(const juce::File& file) {
    if (!file.existsAsFile())
        return std::nullopt;
    const auto parsed = juce::JSON::parse(file.loadFileAsString());
    if (!parsed.isObject())
        return std::nullopt;
    StoredAgentKey key;
    key.token = parsed.getProperty("token", {}).toString();
    key.issuedMs = static_cast<juce::int64>(parsed.getProperty("issuedMs", 0));
    key.port = static_cast<int>(parsed.getProperty("port", 0));
    if (key.token.length() != 64 || key.issuedMs <= 0)
        return std::nullopt;
    return key;
}

bool saveAgentKey(const juce::File& file, const StoredAgentKey& key) {
    file.getParentDirectory().createDirectory();
    auto* object = new juce::DynamicObject();
    object->setProperty("token", key.token);
    object->setProperty("issuedMs", key.issuedMs);
    object->setProperty("port", key.port);
    const auto text = juce::JSON::toString(juce::var(object));
#if JUCE_MAC || JUCE_LINUX
    // Created user-only before the secret is written, so it is never readable by anyone else, not even briefly.
    const auto path = file.getFullPathName().toStdString();
    const int fd = ::open(path.c_str(), O_WRONLY | O_CREAT | O_TRUNC, 0600);
    if (fd < 0)
        return false;
    ::fchmod(fd, 0600);
    const auto bytes = text.toStdString();
    const bool ok = ::write(fd, bytes.data(), bytes.size()) == static_cast<ssize_t>(bytes.size());
    ::close(fd);
    return ok;
#else
    // The user profile folder is already private to this user on Windows.
    return file.replaceWithText(text);
#endif
}

juce::String agentKindLabel(AgentKind kind) {
    switch (kind) {
    case AgentKind::claudeCode:
        return "Claude Code";
    case AgentKind::codex:
        return "Codex";
    case AgentKind::vsCode:
        return "VS Code";
    case AgentKind::other:
        break;
    }
    return "Other";
}

juce::String agentSetupPlace(AgentKind kind) {
    switch (kind) {
    case AgentKind::claudeCode:
        return "run in a terminal";
    case AgentKind::codex:
        return "add to ~/.codex/config.toml";
    case AgentKind::vsCode:
        return "add to ~/.copilot/mcp-config.json";
    case AgentKind::other:
        break;
    }
    return "address and header";
}

juce::String agentSetupText(AgentKind kind, const juce::String& url, const juce::String& token) {
    const auto header = "Authorization: Bearer " + token;
    switch (kind) {
    case AgentKind::claudeCode:
        // --header takes several values, so it goes after the name and the URL or it would swallow them.
        return "claude mcp add --scope user --transport http agent-synth " + url + " --header \"" + header + "\"";
    case AgentKind::codex:
        return "[mcp_servers.agent-synth]\nurl = \"" + url + "\"\nhttp_headers = { \"Authorization\" = \"Bearer " +
               token + "\" }\n";
    case AgentKind::vsCode:
        return "{\n  \"mcpServers\": {\n    \"agent-synth\": {\n      \"type\": \"http\",\n      \"url\": \"" + url +
               "\",\n      \"headers\": { \"Authorization\": \"Bearer " + token +
               "\" },\n      \"tools\": [\"*\"]\n    }\n  }\n}\n";
    case AgentKind::other:
        break;
    }
    return "Address: " + url + "\nHeader: " + header + "\n";
}

} // namespace synth::mcp
