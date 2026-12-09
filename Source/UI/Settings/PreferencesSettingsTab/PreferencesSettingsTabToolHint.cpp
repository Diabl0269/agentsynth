#include "PreferencesSettingsTab.h"
#include "UI/Timeline/ToolHintDuration.h"

// Concern: the "Timeline: tool hint duration" combo (Timeline; docs/timeline/edit-tools.md#the-tool-selected-hint),
// next to the switch that turns the hint off. The status bar reads the key each time it shows the hint, so a pick needs
// nothing pushed. It stays enabled while the hint is off: the choice is kept for when it is turned back on.

void PreferencesSettingsTab::setupToolHintDurationControls() {
    contentHost.addAndMakeVisible(toolHintDurationLabel);
    toolHintDurationLabel.setText("Timeline: tool hint duration", juce::dontSendNotification);
    toolHintDurationLabel.setFont(juce::Font(juce::FontOptions(13.0f)));

    contentHost.addAndMakeVisible(toolHintDurationCombo);
    toolHintDurationCombo.setTitle(synth::ui::kToolHintDurationName);
    toolHintDurationCombo.setTooltip("How long the status bar names a timeline tool after you pick it.");
    for (int i = 0; i < (int)std::size(synth::ui::kToolHintDurations); ++i)
        toolHintDurationCombo.addItem(synth::ui::kToolHintDurations[i].label, i + 1);
    toolHintDurationCombo.setSelectedId(synth::ui::toolHintDurationIndex(appProperties.getUserSettings()) + 1,
                                        juce::dontSendNotification);
    toolHintDurationCombo.onChange = [this] {
        const int index = toolHintDurationCombo.getSelectedId() - 1;
        if (index < 0)
            return;
        appProperties.getUserSettings()->setValue(synth::ui::kToolHintDurationKey,
                                                  synth::ui::kToolHintDurations[index].value);
        appProperties.getUserSettings()->saveIfNeeded();
    };
}
