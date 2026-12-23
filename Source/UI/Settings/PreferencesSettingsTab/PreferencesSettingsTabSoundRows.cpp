#include "PreferencesSettingsTab.h"
#include "PreferencesSettingsTabInternal.h"
#include "UI/Library/SoundBrowser/SoundDetailFields.h"

// Concern: the "Sound list: show ..." rows (docs/layout/sound-browser.md#the-sounds-view; Panels & Windows), one switch
// per detail a loop's row can list. Nothing is pushed from here: MainComponent re-reads the keys on every settings
// write and the Sounds view cross-fades its rows. Chained between the button labels row and the MIDI Remote group.

namespace {
struct SoundRowSwitch {
    const char* key;
    const char* label;
    const char* tooltip;
};
constexpr SoundRowSwitch kSoundRowSwitches[] = {
    {synth::ui::kSoundRowShowBpmKey, "Sound list: show BPM", "Show a loop's tempo in the Sounds list and its footer"},
    {synth::ui::kSoundRowShowBarsKey, "Sound list: show bars",
     "Show how many bars a loop lasts in the Sounds list and its footer"},
    {synth::ui::kSoundRowShowLengthKey, "Sound list: show length",
     "Show how long a sound is in the Sounds list and its footer"},
    {synth::ui::kSoundRowShowKeyKey, "Sound list: show key", "Show a loop's key in the Sounds list and its footer"},
};
} // namespace

void PreferencesSettingsTab::setupSoundRowControls() {
    for (size_t i = 0; i < soundRowToggles.size(); ++i) {
        const auto& spec = kSoundRowSwitches[i];
        auto& toggle = soundRowToggles[i];
        contentHost.addAndMakeVisible(toggle);
        toggle.setButtonText(spec.label);
        toggle.setTitle(spec.label);
        toggle.setTooltip(spec.tooltip);
        toggle.setToggleState(appProperties.getUserSettings()->getBoolValue(spec.key, true),
                              juce::dontSendNotification);
        toggle.onClick = [this, i, key = spec.key] {
            appProperties.getUserSettings()->setValue(key, soundRowToggles[i].getToggleState());
            appProperties.getUserSettings()->saveIfNeeded();
        };
    }
    setupMidiRemoteControls(); // Chained here, the constructor is baselined
}

void PreferencesSettingsTab::layoutSoundRowGroup(
    int& y, int contentWidth, bool previousGroupWasVisible,
    const std::function<bool(std::initializer_list<juce::Component*>)>& groupMatches,
    const std::function<void(std::initializer_list<juce::Component*>, bool)>& setGroupVisible) {
    enterCategory(Category::Panels, y);
    const std::initializer_list<juce::Component*> comps = {&soundRowToggles[0], &soundRowToggles[1],
                                                           &soundRowToggles[2], &soundRowToggles[3]};
    const bool visible = groupMatches(comps);
    setGroupVisible(comps, visible);
    if (visible) {
        if (previousGroupWasVisible) {
            // Same divider math as layoutPanelDetachModeGroup().
            y += 10;
            dividerBounds.push_back(juce::Rectangle<int>{0, y, contentWidth, 1});
            y += 11;
        }
        for (auto& toggle : soundRowToggles) {
            toggle.setBounds({0, y, contentWidth, 24});
            y += 24;
        }
    }
    layoutMidiRemoteGroup(y, contentWidth, visible || previousGroupWasVisible, groupMatches, setGroupVisible);
}
