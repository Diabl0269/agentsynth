#include "AI/Mcp/McpServerController.h"
#include "AgentServerToggle.h"
#include "PreferencesSettingsTab.h"
#include "PreferencesSettingsTabInternal.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

// Concern: the AI group's agent server rows (docs/ai/mcp-server.md#turning-it-on) -- the switch, its plain line, the
// address while it runs and the Copy button. The switch is the writer of mcp::kAgentServerEnabledSettingKey and starts
// or stops the app's server itself. Where there is no server to switch (a plugin instance) the rows never show.
// Laid out under the follow-up suggestions switch, chained from setupAiControls() and layoutAiGroup().

namespace {
constexpr const char* kAgentServerOffLine = "Off unless you turn it on. Lets an agent running on this computer, such "
                                            "as Claude Code, read your patch and build or change it. Each change is "
                                            "one undo step. Nothing outside this computer can connect.";
} // namespace

bool PreferencesSettingsTab::isAgentServerEnabled() const { return agentServerToggle->getToggleState(); }

void PreferencesSettingsTab::setAgentServerEnabled(bool enabled) {
    agentServerToggle->setToggleState(enabled, juce::dontSendNotification);
    applyAgentServerSwitch(enabled);
}

// The setting follows what actually happened: a server that could not start leaves the switch off and says why.
void PreferencesSettingsTab::applyAgentServerSwitch(bool on) {
    juce::String error;
    auto* controller = synth::mcp::McpServerController::current();
    const bool running = controller != nullptr && controller->setRunning(on, error) && on;
    if (on && !running)
        agentServerToggle->setToggleState(false, juce::dontSendNotification);
    appProperties.getUserSettings()->setValue(synth::mcp::kAgentServerEnabledSettingKey, running);
    appProperties.getUserSettings()->saveIfNeeded();
    refreshAgentServerStatus(error);
    resized();
}

void PreferencesSettingsTab::refreshAgentServerStatus(const juce::String& error) {
    auto* controller = synth::mcp::McpServerController::current();
    const bool running = controller != nullptr && controller->isRunning();
    agentServerToggle->setToggleState(running, juce::dontSendNotification);
    juce::String status;
    if (running)
        status = "Listening at " + controller->getUrl() +
                 ". Paste the command into a terminal to connect Claude Code. After a restart or "
                 "off and on, run \"claude mcp remove agent-synth\" first.";
    else if (error.isNotEmpty())
        status = "Could not turn on: " + error + ".";
    agentServerStatusLabel.setText(status, juce::dontSendNotification);
    agentServerStatusLabel.setTitle(status);
}

juce::ToggleButton& PreferencesSettingsTab::agentServerToggleForTest() { return *agentServerToggle; }

void PreferencesSettingsTab::setupAgentServerControls() {
    agentServerToggle = std::make_unique<synth::ui::AgentServerToggle>();
    if (synth::mcp::McpServerController::current() == nullptr)
        return; // never added, so neither shown nor found by the search
    contentHost.addAndMakeVisible(*agentServerToggle);
    agentServerToggle->setTooltip("Starts a small local server (MCP) so an AI agent on this computer can read the "
                                  "patch and add or change modules and cables. Off unless you turn it on.");
    agentServerToggle->describeServer = [](juce::DynamicObject& into) {
        const auto* controller = synth::mcp::McpServerController::current();
        const bool running = controller != nullptr && controller->isRunning();
        into.setProperty("running", running);
        into.setProperty("port", running ? controller->getPort() : 0);
        into.setProperty("url", running ? controller->getUrl() : juce::String());
        into.setProperty("connectCommand", running ? controller->getConnectCommand() : juce::String());
    };
    agentServerToggle->onClick = [this] { applyAgentServerSwitch(agentServerToggle->getToggleState()); };

    contentHost.addAndMakeVisible(agentServerPlainLine);
    agentServerPlainLine.setText(kAgentServerOffLine, juce::dontSendNotification);
    styleMutedHintLabel(agentServerPlainLine);

    contentHost.addAndMakeVisible(agentServerStatusLabel);
    agentServerStatusLabel.setFont(juce::Font(juce::FontOptions(12.0f)));

    contentHost.addAndMakeVisible(agentServerCopyButton);
    agentServerCopyButton.setTitle("Copy connect command");
    agentServerCopyButton.setTooltip("Copies the command that connects Claude Code to Agent Synth. It holds this "
                                     "launch's key, so keep it to yourself.");
    agentServerCopyButton.onClick = [this] {
        if (const auto* controller = synth::mcp::McpServerController::current())
            clipboardWriter(controller->getConnectCommand());
    };
    refreshAgentServerStatus({});
}

void PreferencesSettingsTab::layoutAgentServerGroup(int& y, int contentWidth, const GroupMatchFn& groupMatches,
                                                    const SetVisibleFn& setGroupVisible) {
    if (agentServerToggle->getParentComponent() == nullptr)
        return;
    const std::initializer_list<juce::Component*> comps = {agentServerToggle.get(), &agentServerPlainLine};
    const bool visible = groupMatches(comps);
    setGroupVisible(comps, visible);
    // The address and the Copy button follow the switch, not the search, and fade with it like the usage id row.
    const bool groupShown = groupFades_.at(agentServerToggle.get()).fade->isShown();
    const bool showStatus = agentServerStatusLabel.getText().isNotEmpty();
    const bool showStatusRow = fadeGroup({&agentServerStatusLabel}, groupShown && showStatus);
    const bool showCopy = fadeGroup({&agentServerCopyButton}, groupShown && agentServerToggle->getToggleState());
    if (!visible)
        return;
    y += 12;
    agentServerToggle->setBounds(0, y, contentWidth, 24);
    y += 24;
    const int lineWidth = contentWidth - synth::ui::kSwitchToggleTextX;
    agentServerPlainLine.setBounds(synth::ui::kSwitchToggleTextX, y, lineWidth, kHintHeight + 16);
    y += kHintHeight + 16;
    if (showStatusRow) {
        y += 4;
        agentServerStatusLabel.setBounds(synth::ui::kSwitchToggleTextX, y, lineWidth, kHintHeight + 8);
        y += kHintHeight + 8;
    }
    if (showCopy) {
        y += 4;
        agentServerCopyButton.setBounds(synth::ui::kSwitchToggleTextX, y, 180, 24);
        y += 24;
    }
}
