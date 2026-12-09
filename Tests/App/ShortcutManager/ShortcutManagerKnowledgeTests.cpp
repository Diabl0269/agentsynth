// Concern: the rebindable "Toggle Knowledge for this song" action is registered, named, bound and resolvable.
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManagerTestFixture.h"

TEST_F(ShortcutManagerTest, ToggleKnowledgeIsARegisteredRebindableAction) {
    EXPECT_EQ(ShortcutManager::getActionDescription("toggleKnowledge"), "Toggle Knowledge for this song");
    EXPECT_NE(manager.getBinding("toggleKnowledge"), juce::KeyPress()) << "it has a default key";
    EXPECT_EQ(AppCommands::getCommandForAction("toggleKnowledge"), AppCommands::toggleKnowledge);

    const juce::KeyPress other('j', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0);
    manager.setBinding("toggleKnowledge", other);
    EXPECT_EQ(manager.getBinding("toggleKnowledge"), other);
}

TEST_F(ShortcutManagerTest, ToggleKnowledgeListsInTheActionTable) {
    EXPECT_TRUE(manager.getActionIds().contains("toggleKnowledge"));
    EXPECT_EQ(ShortcutManager::getCategory("toggleKnowledge"), ShortcutCategory::General);
}
