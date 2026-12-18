#pragma once

#include <juce_core/juce_core.h>
#include <optional>

// McpAccessKey.h: the agent server's key that lasts -- how long it is valid, the file it is kept in, and the setup
// text each agent takes (docs/ai/mcp-server.md#the-key). The key is never put in the keychain or the settings file.
namespace synth::mcp {

/** The lifetime setting (int, days): -1 a new key at every start, 0 never expires, 1..3650 days. Absent means 30. */
inline constexpr const char* kAgentKeyDaysSettingKey = "agentServerKeyDays";
inline constexpr int kAgentKeyEveryStart = -1;
inline constexpr int kAgentKeyNever = 0;
inline constexpr int kAgentKeyDefaultDays = 30;
inline constexpr int kAgentKeyMaxDays = 3650;

/** Anything out of range becomes the nearest valid choice; 0 and -1 are kept. */
int clampAgentKeyDays(int days);

/** The key as kept on disk: the secret, when it was made (ms since 1970) and the port it was bound to. */
struct StoredAgentKey {
    juce::String token;
    juce::int64 issuedMs = 0;
    int port = 0;
};

/** When the key stops working (ms since 1970), or 0 when it does not. */
juce::int64 agentKeyExpiryMs(juce::int64 issuedMs, int lifetimeDays);

/** True when a key made at `issuedMs` no longer works at `nowMs` under the lifetime. */
bool agentKeyExpired(juce::int64 issuedMs, juce::int64 nowMs, int lifetimeDays);

/** `<settings root>/agent-server-key.json`. */
juce::File defaultAgentKeyFile();

/** Reads the key file; nullopt when it is missing or unreadable. */
std::optional<StoredAgentKey> loadAgentKey(const juce::File& file);

/** Writes the key file so only this user can read it (mode 0600 from creation on macOS and Linux). False on failure. */
bool saveAgentKey(const juce::File& file, const StoredAgentKey& key);

/** The agents the Copy setup menu writes text for. */
enum class AgentKind { claudeCode, codex, vsCode, other };

/** Menu label of the agent, e.g. "Claude Code". */
juce::String agentKindLabel(AgentKind kind);

/** What to paste into the agent: its command or config text holding the address and the key. */
juce::String agentSetupText(AgentKind kind, const juce::String& url, const juce::String& token);

/** Where `agentSetupText` says to put it (for the menu's second line), e.g. "~/.codex/config.toml". */
juce::String agentSetupPlace(AgentKind kind);

} // namespace synth::mcp
