// PreferencesSettingsTabSoundRowsTests.cpp (docs/layout/sound-browser.md#the-sounds-view): the four "Sound list: show
// ..." switches -- on by default, named and tooltipped for the keyboard and screen readers, and each click writes its
// key.
#include "PreferencesSettingsTabTestFixture.h"
#include "UI/Library/SoundBrowser/SoundDetailFields.h"

TEST_F(PreferencesSettingsTabTest, SoundListSwitchesDefaultToOnAndWriteTheirKeys) {
    PreferencesSettingsTab tab(appProperties);
    const std::pair<const char*, const char*> switches[] = {
        {"Sound list: show BPM", synth::ui::kSoundRowShowBpmKey},
        {"Sound list: show bars", synth::ui::kSoundRowShowBarsKey},
        {"Sound list: show length", synth::ui::kSoundRowShowLengthKey},
        {"Sound list: show key", synth::ui::kSoundRowShowKeyKey}};
    for (const auto& [label, key] : switches) {
        auto* toggle = findToggleByText(tab, label);
        ASSERT_NE(toggle, nullptr) << label;
        EXPECT_TRUE(toggle->getToggleState()) << label;
        EXPECT_EQ(toggle->getTitle(), label);
        EXPECT_FALSE(toggle->getTooltip().isEmpty()) << label;
        EXPECT_TRUE(toggle->getWantsKeyboardFocus()) << label;
        toggle->setToggleState(false, juce::sendNotification); // what a click does
        EXPECT_FALSE(appProperties.getUserSettings()->getBoolValue(key, true)) << label;
    }
    PreferencesSettingsTab again(appProperties);
    EXPECT_FALSE(findToggleByText(again, "Sound list: show key")->getToggleState());
}
