// Concern: turning the agent server on and off -- the kept key and port, the setup text, and reading the saved
// switch and key lifetime at launch. Nothing listens until the person turns the switch on.

#include "AI/Mcp/McpServerController.h"
#include "AI/Mcp/McpAgentAsk.h"
#include <random>

namespace synth::mcp {

namespace {
McpServerController* currentController = nullptr;

constexpr const char* kInstructions =
    "Agent Synth is a modular synthesizer. Call get_patch to see the patch that is open, get_module_catalog for the "
    "modules and their parameters, then apply_patch to build or change it. A merge adds to the patch; a replace "
    "starts over. Every apply is checked and is one undo step for the person using the app. When the person allows it, "
    "ask_agent_synth asks Agent Synth's own AI for a song or a big edit (it uses their AI uses); poll get_ask_result.";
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

McpServerController::McpServerController(std::unique_ptr<McpTools> tools, juce::String appVersion, juce::File keyFile)
    : tools_(std::move(tools))
    , keyFile_(std::move(keyFile)) {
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
    lifetimeDays_ = clampAgentKeyDays(settings.getIntValue(kAgentKeyDaysSettingKey, kAgentKeyDefaultDays));
    agentAiAllowed_ = settings.getBoolValue(kAgentAiEnabledSettingKey, false);
    if (!settings.getBoolValue(kAgentServerEnabledSettingKey, false))
        return;
    juce::String error;
    if (!setRunning(true, error))
        juce::Logger::writeToLog("Agent server did not start: " + error);
}

// The key and the port are kept in a user-only file, so a restart brings the same ones back and an agent already set
// up keeps working. A key that ran out (or lasts one start) is replaced at start; the key is never logged.
bool McpServerController::setRunning(bool shouldRun, juce::String& error) {
    if (!shouldRun) {
        server_ = nullptr;
        return true;
    }
    if (server_ != nullptr)
        return true;
    const auto stored = loadAgentKey(keyFile_);
    const auto now = juce::Time::currentTimeMillis();
    if (stored && !agentKeyExpired(stored->issuedMs, now, lifetimeDays_))
        return startWith(*stored, error);
    StoredAgentKey fresh;
    fresh.token = makeAccessToken();
    fresh.issuedMs = now;
    fresh.port = stored ? stored->port : 0;
    return startWith(fresh, error);
}

bool McpServerController::newKey(juce::String& error) {
    const int port = server_ != nullptr ? server_->getPort() : key_.port;
    server_ = nullptr;
    StoredAgentKey fresh;
    fresh.token = makeAccessToken();
    fresh.issuedMs = juce::Time::currentTimeMillis();
    fresh.port = port;
    return startWith(fresh, error);
}

// Binds the saved port; when it is busy, any free one is used and the note says so (the agent's setup then needs
// copying again). The key file is rewritten with what actually happened.
bool McpServerController::startWith(StoredAgentKey key, juce::String& error) {
    portNote_.clear();
    const auto makeServer = [this, &key] {
        return std::make_unique<McpServer>(key.token, [this](const juce::String& body) { return handleBody(body); });
    };
    auto server = makeServer();
    const int wanted = key.port;
    bool bound = wanted > 0 && server->start(wanted, error);
    if (!bound) {
        server = makeServer();
        error.clear();
        bound = server->start(0, error);
    }
    if (!bound)
        return false;
    key.port = server->getPort();
    if (wanted > 0 && key.port != wanted)
        portNote_ = "Port " + juce::String(wanted) + " was busy, so the server uses " + juce::String(key.port) +
                    " now. Copy the setup again.";
    if (!saveAgentKey(keyFile_, key))
        juce::Logger::writeToLog("Agent server key could not be saved; it will not last past this start");
    key_ = key;
    server->setExpiresAtMs(agentKeyExpiryMs(key_.issuedMs, lifetimeDays_));
    server_ = std::move(server);
    juce::Logger::writeToLog("Agent server listening on 127.0.0.1:" + juce::String(server_->getPort()));
    return true;
}

// A new lifetime re-dates the key now in use from when it was made; it is not renewed.
void McpServerController::setLifetimeDays(int days) {
    lifetimeDays_ = clampAgentKeyDays(days);
    if (server_ != nullptr)
        server_->setExpiresAtMs(agentKeyExpiryMs(key_.issuedMs, lifetimeDays_));
}

int McpServerController::getPort() const noexcept { return server_ != nullptr ? server_->getPort() : 0; }

juce::String McpServerController::getUrl() const {
    return server_ != nullptr ? "http://127.0.0.1:" + juce::String(getPort()) + "/mcp" : juce::String();
}

juce::String McpServerController::getSetupText(AgentKind kind) const {
    return server_ != nullptr ? agentSetupText(kind, getUrl(), key_.token) : juce::String();
}

juce::int64 McpServerController::getKeyExpiryMs() const {
    return server_ != nullptr ? agentKeyExpiryMs(key_.issuedMs, lifetimeDays_) : 0;
}

juce::String McpServerController::getKeyStatus() const {
    if (server_ == nullptr)
        return {};
    if (lifetimeDays_ == kAgentKeyEveryStart)
        return "This key lasts until Agent Synth closes.";
    const auto expiry = getKeyExpiryMs();
    if (expiry == 0)
        return "This key never expires, so keep the setup to yourself: anyone who has it can use the server.";
    const auto when = juce::Time(expiry).formatted("%d %B");
    if (juce::Time::currentTimeMillis() >= expiry)
        return "This key ran out on " + when + ". Press New key and copy the setup again.";
    return "This key works until " + when + ".";
}

juce::String McpServerController::handleBody(const juce::String& body) {
    return handleMcpBody(body, *tools_, identity_);
}

} // namespace synth::mcp
