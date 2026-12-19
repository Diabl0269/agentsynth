#pragma once

#include "AI/Mcp/McpAccessKey.h"
#include "AI/Mcp/McpProtocol.h"
#include "AI/Mcp/McpServer.h"
#include <juce_data_structures/juce_data_structures.h>

// McpServerController.h: the on/off switch of the local agent server and its key (docs/ai/mcp-server.md). Owned by
// the standalone app only, so a plugin instance never listens.
namespace synth::mcp {

/** The settings key of the "MCP server: let AI agents on this computer edit your patch" switch; absent means off. */
inline constexpr const char* kAgentServerEnabledSettingKey = "agentServerEnabled";

/** 64 hex characters from the operating system's secure random source. */
juce::String makeAccessToken();

class McpServerController {
public:
    /** `tools` is what agents may call (McpPatchTools in the app). `keyFile` is where the key is kept. Message thread
     *  only. Registers itself as current(). */
    McpServerController(std::unique_ptr<McpTools> tools, juce::String appVersion,
                        juce::File keyFile = defaultAgentKeyFile());
    ~McpServerController();

    /** The app's controller, or null where there is none (a plugin instance, most tests). Message thread only. */
    static McpServerController* current();

    /** Reads the key lifetime and the "Let agents use Agent Synth's AI" switch and, when `settings` has the server
     *  switch on, starts the server; otherwise opens nothing. */
    void startIfEnabled(const juce::PropertiesFile& settings);

    /** Starts the server on its saved port with its saved key (a new key when there is none, it ran out or it lasts
     *  one start), or stops it. False with `error` when it could not start. */
    bool setRunning(bool shouldRun, juce::String& error);

    /** Revokes the key: a new one on the same port; every agent that had the old one is locked out. */
    bool newKey(juce::String& error);

    /** How long a key lasts, in days (see kAgentKeyDaysSettingKey). A running server's expiry follows at once. */
    void setLifetimeDays(int days);
    int getLifetimeDays() const noexcept { return lifetimeDays_; }

    /** The second switch: whether an agent's ask_agent_synth may send (kAgentAiEnabledSettingKey). Off by default. */
    void setAgentAiAllowed(bool allowed) noexcept { agentAiAllowed_ = allowed; }
    bool isAgentAiAllowed() const noexcept { return agentAiAllowed_; }

    bool isRunning() const noexcept { return server_ != nullptr; }
    int getPort() const noexcept;
    /** http://127.0.0.1:<port>/mcp, or empty while stopped. */
    juce::String getUrl() const;
    /** The text to paste into `kind`, or empty while stopped. Holds the key. */
    juce::String getSetupText(AgentKind kind) const;
    /** The command that connects Claude Code to the running server, or empty while stopped. Holds the key. */
    juce::String getConnectCommand() const { return getSetupText(AgentKind::claudeCode); }

    /** When the running key stops working (ms since 1970), 0 when it never does or while stopped. */
    juce::int64 getKeyExpiryMs() const;
    /** One line about the running key: when it ends, or that it does not. Empty while stopped. */
    juce::String getKeyStatus() const;
    /** Empty, or the sentence saying the saved port was busy and which one is used now. */
    const juce::String& getPortNote() const noexcept { return portNote_; }

private:
    juce::String handleBody(const juce::String& body);
    bool startWith(StoredAgentKey key, juce::String& error);

    std::unique_ptr<McpTools> tools_;
    ServerIdentity identity_;
    juce::File keyFile_;
    StoredAgentKey key_;
    int lifetimeDays_ = kAgentKeyDefaultDays;
    bool agentAiAllowed_ = false;
    juce::String portNote_;
    std::unique_ptr<McpServer> server_;
};

} // namespace synth::mcp
