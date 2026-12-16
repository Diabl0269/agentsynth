// Concern: turning the agent server on and off -- the per-start token, the port, the connect command, and reading the
// saved switch at launch. Nothing listens until the person turns the switch on.

#include "AI/Mcp/McpServerController.h"
#include <random>

namespace synth::mcp {

namespace {
McpServerController* currentController = nullptr;

constexpr const char* kInstructions =
    "Agent Synth is a modular synthesizer. Call get_patch to see the patch that is open, get_module_catalog for the "
    "modules and their parameters, then apply_patch to build or change it. A merge adds to the patch; a replace "
    "starts over. Every apply is checked and is one undo step for the person using the app.";
} // namespace

// std::random_device is the operating system's secure source on every platform this builds for (arc4random on
// macOS, getrandom or /dev/urandom on Linux, RtlGenRandom on Windows); juce::Random is not, so it is never used here.
juce::String makeAccessToken() {
    std::random_device device;
    juce::String token;
    for (int i = 0; i < 8; ++i)
        token << juce::String::toHexString(static_cast<int>(device())).paddedLeft('0', 8);
    return token;
}

McpServerController::McpServerController(std::unique_ptr<McpTools> tools, juce::String appVersion)
    : tools_(std::move(tools)) {
    jassert(tools_ != nullptr);
    identity_.version = std::move(appVersion);
    identity_.instructions = kInstructions;
    jassert(currentController == nullptr);
    currentController = this;
}

McpServerController::~McpServerController() {
    server_ = nullptr;
    if (currentController == this)
        currentController = nullptr;
}

McpServerController* McpServerController::current() { return currentController; }

void McpServerController::startIfEnabled(const juce::PropertiesFile& settings) {
    if (!settings.getBoolValue(kAgentServerEnabledSettingKey, false))
        return;
    juce::String error;
    if (!setRunning(true, error))
        juce::Logger::writeToLog("Agent server did not start: " + error);
}

// Each start gets a new token, so turning the switch off and on again also locks out every client that had the old
// command. The token is never logged.
bool McpServerController::setRunning(bool shouldRun, juce::String& error) {
    if (!shouldRun) {
        server_ = nullptr;
        token_.clear();
        return true;
    }
    if (server_ != nullptr)
        return true;
    token_ = makeAccessToken();
    auto server = std::make_unique<McpServer>(token_, [this](const juce::String& body) { return handleBody(body); });
    if (!server->start(0, error)) {
        token_.clear();
        return false;
    }
    server_ = std::move(server);
    juce::Logger::writeToLog("Agent server listening on 127.0.0.1:" + juce::String(server_->getPort()));
    return true;
}

int McpServerController::getPort() const noexcept { return server_ != nullptr ? server_->getPort() : 0; }

juce::String McpServerController::getUrl() const {
    return server_ != nullptr ? "http://127.0.0.1:" + juce::String(getPort()) + "/mcp" : juce::String();
}

// --header takes several values, so it goes after the name and the URL or it would swallow them.
juce::String McpServerController::getConnectCommand() const {
    if (server_ == nullptr)
        return {};
    return "claude mcp add --scope user --transport http agent-synth " + getUrl() +
           " --header \"Authorization: Bearer " + token_ + "\"";
}

juce::String McpServerController::handleBody(const juce::String& body) {
    return handleMcpBody(body, *tools_, identity_);
}

} // namespace synth::mcp
