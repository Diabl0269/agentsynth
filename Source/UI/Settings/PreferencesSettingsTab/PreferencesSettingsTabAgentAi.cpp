#include "AI/Mcp/McpAgentAsk.h"
#include "AI/Mcp/McpServerController.h"
#include "PreferencesSettingsTab.h"
#include "PreferencesSettingsTabInternal.h"
#include "UI/Theme/AppLookAndFeel/TickToggleMetrics.h"

// Concern: the second agent switch, "Let agents use Agent Synth's AI" (docs/ai/mcp-server.md#asking-agent-synths-ai).
// It sits under the key rows, shows only while the server switch is on and fades with them. It is the writer of
// mcp::kAgentAiEnabledSettingKey and tells the running controller at once; off by default, because an agent's request
// spends the person's AI uses.

namespace {
constexpr const char* kAgentAiPlainLine = "Your agent can ask our AI for a song or a big edit. Each request shows in "
                                          "the AI chat, uses your AI uses like a message you send, and is one undo "
                                          "step.";
} // namespace

void PreferencesSettingsTab::setAgentAiEnabled(bool enabled) {
    agentAiToggle.setToggleState(enabled, juce::dontSendNotification);
    applyAgentAiSwitch(enabled);
}

void PreferencesSettingsTab::applyAgentAiSwitch(bool on) {
    appProperties.getUserSettings()->setValue(synth::mcp::kAgentAiEnabledSettingKey, on);
    appProperties.getUserSettings()->saveIfNeeded();
    if (auto* controller = synth::mcp::McpServerController::current())
        controller->setAgentAiAllowed(on);
}

void PreferencesSettingsTab::setupAgentAiControls() {
    contentHost.addAndMakeVisible(agentAiToggle);
    agentAiToggle.setComponentID("agentAiToggle");
    agentAiToggle.setTitle(agentAiToggle.getButtonText());
    agentAiToggle.setTooltip("Lets an agent connected to the MCP server ask Agent Synth's own AI for a song or a big "
                             "edit. Each request counts against your AI uses. Off unless you turn it on.");
    agentAiToggle.setToggleState(
        appProperties.getUserSettings()->getBoolValue(synth::mcp::kAgentAiEnabledSettingKey, false),
        juce::dontSendNotification);
    agentAiToggle.onClick = [this] { applyAgentAiSwitch(agentAiToggle.getToggleState()); };

    contentHost.addAndMakeVisible(agentAiPlainLine);
    agentAiPlainLine.setText(kAgentAiPlainLine, juce::dontSendNotification);
    styleMutedHintLabel(agentAiPlainLine);
}

// Indented under the server switch's text, like the key rows: it is a choice within the server, not beside it.
void PreferencesSettingsTab::layoutAgentAiRows(int& y, int contentWidth, int left, bool rowsShown) {
    if (!rowsShown)
        return;
    addAiGroupLine(dividerBounds, y, contentWidth, left);
    agentAiToggle.setBounds(left, y, contentWidth - left, 24);
    y += 24;
    const int textLeft = left + synth::ui::kSwitchToggleTextX;
    agentAiPlainLine.setBounds(textLeft, y, contentWidth - textLeft, kHintHeight + 16);
    y += kHintHeight + 16;
}
