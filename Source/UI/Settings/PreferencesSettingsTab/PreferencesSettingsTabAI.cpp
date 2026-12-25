#include "PreferencesSettingsTab.h"
#include "UserSettings.h"

// Concern: the AI group -- the "Show follow-up suggestions" switch (docs/ai/chat-component.md, Follow-ups), "Apply
// plans by themselves" (same page, Plans that apply by themselves), then the
// agent server rows (...AgentServer.cpp). The chat
// reads the key when it draws and follows the settings file, so nothing is pushed from here. It is the last category,
// laid out after the Privacy group.

static constexpr int kAiRowGap = 6;

bool PreferencesSettingsTab::isShowFollowUpSuggestionsEnabled() const {
    return followUpSuggestionsToggle.getToggleState();
}

void PreferencesSettingsTab::setShowFollowUpSuggestionsEnabled(bool enabled) {
    followUpSuggestionsToggle.setToggleState(enabled, juce::dontSendNotification);
    persistShowFollowUpSuggestions(enabled);
}

void PreferencesSettingsTab::persistShowFollowUpSuggestions(bool enabled) {
    appProperties.getUserSettings()->setValue(synth::kShowFollowUpSuggestionsSettingKey, enabled);
    appProperties.getUserSettings()->saveIfNeeded();
}

void PreferencesSettingsTab::syncFollowUpSuggestionsFromSettings() {
    followUpSuggestionsToggle.setToggleState(
        appProperties.getUserSettings()->getBoolValue(synth::kShowFollowUpSuggestionsSettingKey, true),
        juce::dontSendNotification);
    applyPlansToggle.setToggleState(
        appProperties.getUserSettings()->getBoolValue(synth::kApplyPlansByThemselvesSettingKey, false),
        juce::dontSendNotification);
}

void PreferencesSettingsTab::setupAiControls() {
    contentHost.addAndMakeVisible(followUpSuggestionsToggle);
    followUpSuggestionsToggle.setTooltip("When on (the default), a row of follow-up suggestions appears under the "
                                         "assistant's latest reply. Pressing one sends it as your message.");
    syncFollowUpSuggestionsFromSettings();
    followUpSuggestionsToggle.onClick = [this] {
        persistShowFollowUpSuggestions(followUpSuggestionsToggle.getToggleState());
    };
    contentHost.addAndMakeVisible(applyPlansToggle);
    applyPlansToggle.setTooltip("When on, a plan goes into your project as soon as it arrives, with Undo on its card. "
                                "It still waits when music is already in its place. Songs always wait for Build.");
    applyPlansToggle.onClick = [this] {
        appProperties.getUserSettings()->setValue(synth::kApplyPlansByThemselvesSettingKey,
                                                  applyPlansToggle.getToggleState());
        appProperties.getUserSettings()->saveIfNeeded();
    };
    setupAgentServerControls();
}

void PreferencesSettingsTab::layoutAiGroup(int& y, int contentWidth, const GroupMatchFn& groupMatches,
                                           const SetVisibleFn& setGroupVisible) {
    enterCategory(Category::AI, y);
    const std::initializer_list<juce::Component*> comps = {&followUpSuggestionsToggle, &applyPlansToggle};
    const bool visible = groupMatches(comps);
    setGroupVisible(comps, visible);
    if (visible) {
        if (y > 0) {
            y += 10;
            dividerBounds.push_back(juce::Rectangle<int>{0, y, contentWidth, 1});
            y += 11;
        }
        followUpSuggestionsToggle.setBounds(0, y, contentWidth, 24);
        y += 24 + kAiRowGap;
        applyPlansToggle.setBounds(0, y, contentWidth, 24);
        y += 24;
    }
    layoutAgentServerGroup(y, contentWidth, groupMatches, setGroupVisible);
}
