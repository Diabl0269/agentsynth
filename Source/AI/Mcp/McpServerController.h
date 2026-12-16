#pragma once

#include "AI/Mcp/McpProtocol.h"
#include "AI/Mcp/McpServer.h"
#include <juce_data_structures/juce_data_structures.h>

// McpServerController.h: the on/off switch of the local agent server (docs/ai/mcp-server.md). Owned by the
// standalone app only, so a plugin instance never listens.
namespace synth::mcp {

/** The settings key of the "Let AI agents on this computer edit the patch" switch; absent means off. */
inline constexpr const char* kAgentServerEnabledSettingKey = "agentServerEnabled";

/** 64 hex characters from the operating system's secure random source. */
juce::String makeAccessToken();

class McpServerController {
public:
    /** `tools` is what agents may call (McpPatchTools in the app). Message thread only. Registers itself as current().
     */
    McpServerController(std::unique_ptr<McpTools> tools, juce::String appVersion);
    ~McpServerController();

    /** The app's controller, or null where there is none (a plugin instance, most tests). Message thread only. */
    static McpServerController* current();

    /** Starts the server when `settings` has the switch on; otherwise opens nothing. */
    void startIfEnabled(const juce::PropertiesFile& settings);

    /** Starts (with a fresh token and port) or stops the server. False with `error` when it could not start. */
    bool setRunning(bool shouldRun, juce::String& error);

    bool isRunning() const noexcept { return server_ != nullptr; }
    int getPort() const noexcept;
    /** http://127.0.0.1:<port>/mcp, or empty while stopped. */
    juce::String getUrl() const;
    /** The command that connects Claude Code to the running server, or empty while stopped. Holds the token. */
    juce::String getConnectCommand() const;

private:
    juce::String handleBody(const juce::String& body);

    std::unique_ptr<McpTools> tools_;
    ServerIdentity identity_;
    juce::String token_;
    std::unique_ptr<McpServer> server_;
};

} // namespace synth::mcp
