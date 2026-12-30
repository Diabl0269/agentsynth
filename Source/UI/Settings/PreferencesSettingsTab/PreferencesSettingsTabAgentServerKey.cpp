#include "AI/Mcp/McpServerController.h"
#include "AgentServerToggle.h"
#include "PreferencesSettingsTab.h"
#include "PreferencesSettingsTabInternal.h"
#include "UI/Layout/DialogKeyboard.h"

// Concern: the agent server's key rows (docs/ai/mcp-server.md#the-key) -- how long the key lasts (presets or any number
// of days), New key, and the agent menu with Copy setup. They appear under the address while the switch is on, fading
// like the status line. The lifetime is saved as mcp::kAgentKeyDaysSettingKey and handed to the running controller.

namespace {
enum LifetimeId { everyStart = 1, days7, days30, days90, never, custom };

int daysOfId(int id, int customDays) {
    switch (id) {
    case everyStart:
        return synth::mcp::kAgentKeyEveryStart;
    case days7:
        return 7;
    case days30:
        return 30;
    case days90:
        return 90;
    case never:
        return synth::mcp::kAgentKeyNever;
    default:
        return juce::jlimit(1, synth::mcp::kAgentKeyMaxDays, customDays);
    }
}

int idOfDays(int days) {
    switch (days) {
    case synth::mcp::kAgentKeyEveryStart:
        return everyStart;
    case 7:
        return days7;
    case 30:
        return days30;
    case 90:
        return days90;
    case synth::mcp::kAgentKeyNever:
        return never;
    default:
        return custom;
    }
}

constexpr synth::mcp::AgentKind kAgents[] = {synth::mcp::AgentKind::claudeCode, synth::mcp::AgentKind::codex,
                                             synth::mcp::AgentKind::vsCode, synth::mcp::AgentKind::other};
} // namespace

void PreferencesSettingsTab::setupAgentKeyControls() {
    contentHost.addAndMakeVisible(agentKeyLabel);
    agentKeyLabel.setFont(juce::Font(juce::FontOptions(12.0f)));

    contentHost.addAndMakeVisible(agentKeyLifetimeCombo);
    agentKeyLifetimeCombo.setTitle("How long the key lasts");
    agentKeyLifetimeCombo.setTooltip("How long the key an agent uses stays valid. When it runs out, copy the setup "
                                     "into your agent again. \"Every start\" gives a new key each time the app opens.");
    agentKeyLifetimeCombo.addItem("Every start", everyStart);
    agentKeyLifetimeCombo.addItem("7 days", days7);
    agentKeyLifetimeCombo.addItem("30 days", days30);
    agentKeyLifetimeCombo.addItem("90 days", days90);
    agentKeyLifetimeCombo.addItem("Never", never);
    agentKeyLifetimeCombo.addItem("Custom days", custom);
    agentKeyLifetimeCombo.onChange = [this] {
        const int id = agentKeyLifetimeCombo.getSelectedId();
        if (id == custom && agentKeyDaysEditor.getText().isEmpty())
            agentKeyDaysEditor.setText(juce::String(synth::mcp::kAgentKeyDefaultDays), juce::dontSendNotification);
        applyAgentKeyLifetime(daysOfId(id, agentKeyDaysEditor.getText().getIntValue()));
    };

    contentHost.addAndMakeVisible(agentKeyDaysEditor);
    agentKeyDaysEditor.setTitle("Custom key lifetime in days");
    agentKeyDaysEditor.setTooltip("Any whole number of days from 1 to 3650.");
    agentKeyDaysEditor.setMultiLine(false);
    agentKeyDaysEditor.setReturnKeyStartsNewLine(false);
    agentKeyDaysEditor.setSelectAllWhenFocused(true);
    agentKeyDaysEditor.setJustification(juce::Justification::centred);
    agentKeyDaysEditor.setInputRestrictions(4, "0123456789");
    agentKeyDaysEditor.onReturnKey = [this] { commitAgentKeyDays(); };
    agentKeyDaysEditor.onFocusLost = [this] { commitAgentKeyDays(); };
    synth::ui::bubbleEscapeToParents(agentKeyDaysEditor);
    contentHost.addAndMakeVisible(agentKeyDaysUnit);
    agentKeyDaysUnit.setFont(juce::Font(juce::FontOptions(12.0f)));

    contentHost.addAndMakeVisible(agentSetupCombo);
    agentSetupCombo.setTitle("Which agent to write the setup for");
    agentSetupCombo.setTooltip("Each agent takes the address and key in its own form. Pick yours, then press Copy "
                               "setup.");
    for (int i = 0; i < static_cast<int>(std::size(kAgents)); ++i)
        agentSetupCombo.addItem(
            synth::mcp::agentKindLabel(kAgents[i]) + " (" + synth::mcp::agentSetupPlace(kAgents[i]) + ")", i + 1);
    agentSetupCombo.setSelectedId(1, juce::dontSendNotification);

    contentHost.addAndMakeVisible(agentServerCopyButton);
    agentServerCopyButton.setTitle("Copy setup");
    agentServerCopyButton.setTooltip("Copies the text that sets up the agent you picked. It holds the key, so keep it "
                                     "to yourself.");
    agentServerCopyButton.onClick = [this] { pressAgentCopySetup(); };

    contentHost.addAndMakeVisible(agentKeyNewButton);
    agentKeyNewButton.setTitle("New key");
    agentKeyNewButton.setTooltip("Makes a new key. Every agent that has the old one stops working until you copy the "
                                 "new setup into it.");
    agentKeyNewButton.onClick = [this] { pressAgentNewKey(); };
    syncAgentKeyControls();
}

void PreferencesSettingsTab::syncAgentKeyControls() {
    const int days = synth::mcp::clampAgentKeyDays(appProperties.getUserSettings()->getIntValue(
        synth::mcp::kAgentKeyDaysSettingKey, synth::mcp::kAgentKeyDefaultDays));
    const int id = idOfDays(days);
    if (id == custom)
        agentKeyDaysEditor.setText(juce::String(days), juce::dontSendNotification);
    agentKeyLifetimeCombo.setSelectedId(id, juce::dontSendNotification);
    if (auto* controller = synth::mcp::McpServerController::current())
        controller->setLifetimeDays(days);
}

void PreferencesSettingsTab::applyAgentKeyLifetime(int days) {
    appProperties.getUserSettings()->setValue(synth::mcp::kAgentKeyDaysSettingKey, days);
    appProperties.getUserSettings()->saveIfNeeded();
    if (auto* controller = synth::mcp::McpServerController::current())
        controller->setLifetimeDays(days);
    refreshAgentServerStatus({});
    resized();
}

// Any number is kept in 1-3650; an empty or zero field is 1, never "never" (that is its own choice).
void PreferencesSettingsTab::commitAgentKeyDays() {
    if (agentKeyLifetimeCombo.getSelectedId() != custom)
        return;
    const int clamped = juce::jlimit(1, synth::mcp::kAgentKeyMaxDays, agentKeyDaysEditor.getText().getIntValue());
    agentKeyDaysEditor.setText(juce::String(clamped), juce::dontSendNotification);
    applyAgentKeyLifetime(clamped);
}

void PreferencesSettingsTab::pressAgentNewKey() {
    juce::String error;
    if (auto* controller = synth::mcp::McpServerController::current())
        controller->newKey(error);
    refreshAgentServerStatus(error);
    resized();
}

void PreferencesSettingsTab::pressAgentCopySetup() {
    const auto* controller = synth::mcp::McpServerController::current();
    const int index = juce::jlimit(0, static_cast<int>(std::size(kAgents)) - 1, agentSetupCombo.getSelectedId() - 1);
    if (controller != nullptr)
        clipboardWriter(controller->getSetupText(kAgents[index]));
}

PreferencesSettingsTab::AgentKeyRowFades PreferencesSettingsTab::fadeAgentKeyRows(bool on) {
    AgentKeyRowFades rows;
    rows.lifetime = fadeGroup({&agentKeyLabel, &agentKeyLifetimeCombo}, on);
    rows.custom =
        fadeGroup({&agentKeyDaysEditor, &agentKeyDaysUnit}, on && agentKeyLifetimeCombo.getSelectedId() == custom);
    rows.buttons = fadeGroup({&agentSetupCombo, &agentServerCopyButton, &agentKeyNewButton}, on);
    return rows;
}

void PreferencesSettingsTab::layoutAgentKeyRows(int& y, int contentWidth, int left, const AgentKeyRowFades& rows) {
    if (rows.lifetime || rows.buttons)
        addAiGroupLine(dividerBounds, y, contentWidth, left);
    if (rows.lifetime) {
        juce::Rectangle<int> row(left, y, contentWidth - left, 24);
        agentKeyLabel.setBounds(row.removeFromLeft(64));
        agentKeyLifetimeCombo.setBounds(row.removeFromLeft(130));
        if (rows.custom) {
            row.removeFromLeft(8);
            agentKeyDaysEditor.setBounds(row.removeFromLeft(48));
            row.removeFromLeft(4);
            agentKeyDaysUnit.setBounds(row.removeFromLeft(36));
        }
        y += 24;
    }
    if (rows.buttons) {
        y += rows.lifetime ? 6 : 0;
        juce::Rectangle<int> row(left, y, contentWidth - left, 24);
        agentSetupCombo.setBounds(row.removeFromLeft(juce::jmin(260, row.getWidth() - 200)));
        row.removeFromLeft(8);
        agentServerCopyButton.setBounds(row.removeFromLeft(100));
        row.removeFromLeft(8);
        agentKeyNewButton.setBounds(row.removeFromLeft(80));
        y += 24;
    }
}
