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
constexpr const char* kAgentServerOffLine = "Off unless you turn it on. MCP is the standard way AI agents talk to "
                                            "apps: an agent on this computer, such as Claude Code, can read your "
                                            "patch and build or change it, one undo step each. Only this computer "
                                            "can connect.";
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
        status = "Listening at " + controller->getUrl() + ". " + controller->getKeyStatus() + " " +
                 controller->getPortNote() + " Pick your agent, press Copy setup and paste it there.";
    else if (error.isNotEmpty())
        status = "Could not turn on: " + error + ".";
    status = status.replace("  ", " ");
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
        into.setProperty("keyDays", controller != nullptr ? controller->getLifetimeDays() : 0);
        into.setProperty("keyExpiresMs", running ? static_cast<double>(controller->getKeyExpiryMs()) : 0.0);
        into.setProperty("portNote", controller != nullptr ? controller->getPortNote() : juce::String());
        into.setProperty("agentAi", controller != nullptr && controller->isAgentAiAllowed());
    };
    agentServerToggle->onClick = [this] { applyAgentServerSwitch(agentServerToggle->getToggleState()); };

    contentHost.addAndMakeVisible(agentServerPlainLine);
    agentServerPlainLine.setText(kAgentServerOffLine, juce::dontSendNotification);
    styleMutedHintLabel(agentServerPlainLine);

    contentHost.addAndMakeVisible(agentServerStatusLabel);
    agentServerStatusLabel.setFont(juce::Font(juce::FontOptions(12.0f)));
    agentServerStatusLabel.setMinimumHorizontalScale(1.0f); // wrap the address line, never squeeze it

    setupAgentKeyControls();
    setupAgentAiControls();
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
    const auto keyRows = fadeAgentKeyRows(groupShown && agentServerToggle->getToggleState());
    const bool aiRows =
        fadeGroup({&agentAiToggle, &agentAiPlainLine}, groupShown && agentServerToggle->getToggleState());
    if (!visible)
        return;
    // Indented under the chat switches; the full-width category line when those are filtered away but rows from
    // another category sit above; none when the server rows are the first on the page.
    if (y > sectionStartY[static_cast<int>(Category::AI)])
        addAiGroupLine(dividerBounds, y, contentWidth, synth::ui::kSwitchToggleTextX);
    else if (y > 0)
        addAiGroupLine(dividerBounds, y, contentWidth, 0);
    agentServerToggle->setBounds(0, y, contentWidth, 24);
    y += 24;
    const int lineWidth = contentWidth - synth::ui::kSwitchToggleTextX;
    agentServerPlainLine.setBounds(synth::ui::kSwitchToggleTextX, y, lineWidth, kHintHeight + 16);
    y += kHintHeight + 16;
    if (showStatusRow) {
        y += 4;
        agentServerStatusLabel.setBounds(synth::ui::kSwitchToggleTextX, y, lineWidth, kHintHeight + 16);
        y += kHintHeight + 16;
    }
    layoutAgentKeyRows(y, contentWidth, synth::ui::kSwitchToggleTextX, keyRows);
    layoutAgentAiRows(y, contentWidth, synth::ui::kSwitchToggleTextX, aiRows);
}
