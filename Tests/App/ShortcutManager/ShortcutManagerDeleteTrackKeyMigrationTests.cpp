// Concern: Delete Focused Track's default moved from Cmd+Backspace to plain Backspace; the one-shot migration
// (migrateDeleteTrackPlainBackspace) moves an install's saved old default and leaves a user's own key alone.
#include "../../TestSettingsHelpers.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Timeline/DeleteTrackKey.h"
#include <gtest/gtest.h>

namespace {

const juce::KeyPress kBackspace(juce::KeyPress::backspaceKey, juce::ModifierKeys::noModifiers, 0);
const juce::KeyPress kDelete(juce::KeyPress::deleteKey, juce::ModifierKeys::noModifiers, 0);
const juce::KeyPress kCmdBackspace(juce::KeyPress::backspaceKey, juce::ModifierKeys::commandModifier, 0);
const juce::KeyPress kCtrlK('k', juce::ModifierKeys::ctrlModifier, 0);

const juce::StringArray kTouchedKeys{"shortcut_timelineDeleteFocusedTrack",
                                     "shortcutMigration_deleteTrackPlainBackspace"};

void save(const juce::KeyPress& key, bool forgetMigrated) {
    juce::ApplicationProperties props;
    props.setStorageParameters(synth::test::userSettingsTestOptions());
    auto* settings = props.getUserSettings();
    ASSERT_NE(settings, nullptr);
    if (forgetMigrated)
        settings->removeValue("shortcutMigration_deleteTrackPlainBackspace");
    settings->setValue("shortcut_timelineDeleteFocusedTrack", ShortcutManager::encodeKeyPress(key));
    settings->saveIfNeeded();
}

juce::KeyPress load() {
    ShortcutManager manager;
    juce::ApplicationProperties props;
    props.setStorageParameters(synth::test::userSettingsTestOptions());
    manager.loadFromProperties(props);
    return manager.getBinding("timelineDeleteFocusedTrack");
}

} // namespace

TEST(ShortcutManagerDeleteTrackKeyMigrationTests, ASavedCmdBackspaceMovesToPlainBackspaceAndPersists) {
    synth::test::PersistedKeysGuard guard(kTouchedKeys);
    save(kCmdBackspace, true);
    EXPECT_EQ(load(), kBackspace);
    EXPECT_EQ(load(), kBackspace) << "the second launch reads the persisted key";
}

TEST(ShortcutManagerDeleteTrackKeyMigrationTests, AUserRebindStays) {
    synth::test::PersistedKeysGuard guard(kTouchedKeys);
    save(kCtrlK, true);
    EXPECT_EQ(load(), kCtrlK);
}

TEST(ShortcutManagerDeleteTrackKeyMigrationTests, BindingCmdBackspaceAgainAfterwardsSticks) {
    synth::test::PersistedKeysGuard guard(kTouchedKeys);
    save(kCmdBackspace, true);
    EXPECT_EQ(load(), kBackspace);
    save(kCmdBackspace, false);
    EXPECT_EQ(load(), kCmdBackspace) << "the flag stops the migration re-firing";
}

TEST(ShortcutManagerDeleteTrackKeyMigrationTests, DeleteCountsOnlyWhileTheDefaultStands) {
    ShortcutManager manager;
    EXPECT_TRUE(synth::ui::isDeleteTrackKey(&manager, kBackspace));
    EXPECT_TRUE(synth::ui::isDeleteTrackKey(&manager, kDelete));
    EXPECT_FALSE(synth::ui::isDeleteTrackKey(&manager, kCmdBackspace));
    manager.setBinding("timelineDeleteFocusedTrack", kCtrlK);
    EXPECT_TRUE(synth::ui::isDeleteTrackKey(&manager, kCtrlK));
    EXPECT_FALSE(synth::ui::isDeleteTrackKey(&manager, kDelete)) << "a rebind replaces both keys";
    EXPECT_FALSE(synth::ui::isDeleteTrackKey(&manager, kBackspace));
}
