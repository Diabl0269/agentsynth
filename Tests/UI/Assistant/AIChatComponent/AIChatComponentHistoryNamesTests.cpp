// AIChatComponentHistoryNamesTests.cpp
// Chat names in History: the auto name from a song's plan, a rename and a pin that no save overwrites, the project
// line, and the row menu's rename, pin and delete through the real list. Mocks and the fixture are in
// AIChatComponentTestFixture.h.

#include "../../../TestWait.h"
#include "AIChatComponentTestFixture.h"
#include "UI/Assistant/AIChatComponent/ChatHistoryPicker.h"

namespace {

using synth::LocalConversation;
using synth::LocalHistoryStore;
namespace picker = synth::chat_history;

void configureNamesProps(juce::ApplicationProperties& props) {
    juce::PropertiesFile::Options options;
    options.applicationName = "Test";
    options.filenameSuffix = "test";
    options.storageFormat = juce::PropertiesFile::storeAsXML;
    props.setStorageParameters(options);
}

// A chat over a temporary history folder, with the real local source behind its History list.
struct NamesRig {
    AudioEngine engine;
    synth::AIIntegrationService service{engine.getGraph()};
    juce::ApplicationProperties props;
    std::unique_ptr<synth::AIChatComponent> chat;
    juce::File dir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("AIChatNames_" + juce::Uuid().toString());

    NamesRig() {
        service.setProvider(std::make_unique<MockChatProvider>());
        configureNamesProps(props);
        dir.deleteRecursively();
        chat = std::make_unique<synth::AIChatComponent>(service, props);
        chat->setSize(400, 600);
        chat->setLocalHistoryDirectoryForTesting(dir);
        chat->setHistorySourcesForTesting(std::make_unique<synth::LocalHistorySource>(dir), nullptr);
    }
    ~NamesRig() { dir.deleteRecursively(); }

    void send(const juce::String& text) {
        juce::TextEditor* input = nullptr;
        for (auto* child : chat->getChildren())
            if (auto* editor = dynamic_cast<juce::TextEditor*>(child))
                input = editor;
        ASSERT_NE(input, nullptr);
        const auto before = chat->getMessageCountForTesting();
        input->setText(text);
        chat->triggerSend();
        synth::test::waitUntil([&] { return chat->getMessageCountForTesting() >= before + 2; });
    }

    synth::LocalConversationSummary onlyChat() const {
        const auto list = LocalHistoryStore::list(dir);
        EXPECT_EQ(list.size(), 1u);
        return list.empty() ? synth::LocalConversationSummary{} : list.front();
    }

    // Runs the row menu item called `text` on the nth listed row, as choosing it would.
    void chooseMenuItem(int row, const juce::String& text) {
        chat->simulateHistoryButtonClick();
        auto* list = chat->historyListForTesting();
        ASSERT_NE(list, nullptr);
        auto menu = picker::rowMenuForTest(*list, row);
        juce::PopupMenu::MenuItemIterator it(menu);
        while (it.next())
            if (it.getItem().text == text) {
                it.getItem().action();
                return;
            }
        FAIL() << "no menu item " << text;
    }
};

} // namespace

TEST_F(AIChatComponentTest, AChatWithNoSongIsNamedFromItsFirstRequest) {
    NamesRig rig;
    rig.send("a warm pad please");
    const auto saved = rig.onlyChat();
    EXPECT_EQ(saved.title, "a warm pad please");
    EXPECT_EQ(saved.titleSource, LocalHistoryStore::kTitleAuto);
    EXPECT_TRUE(saved.projectName.isEmpty());
}

TEST_F(AIChatComponentTest, OnceASongExistsThePlanTitleNamesTheChatAndTheProjectIsRecorded) {
    NamesRig rig;
    rig.chat->currentProjectName = [] { return juce::String("Default"); };
    rig.send("make me something that goes hard");
    rig.chat->noteBuiltForTesting("Acid Two-Step Psy Rush");
    const auto saved = rig.onlyChat();
    EXPECT_EQ(saved.title, "Acid Two-Step Psy Rush");
    EXPECT_EQ(saved.titleSource, LocalHistoryStore::kTitleAuto);
    EXPECT_EQ(saved.projectName, "Default") << "the open project's name, as the host reports it";
    EXPECT_TRUE(saved.projectPath.isEmpty()) << "an unsaved project has no file to point at";

    // A later exchange keeps the name instead of going back to the first request.
    rig.send("louder");
    EXPECT_EQ(rig.onlyChat().title, "Acid Two-Step Psy Rush");
}

TEST_F(AIChatComponentTest, AProjectOnDiskIsRecordedWithItsPath) {
    NamesRig rig;
    const auto project = rig.dir.getChildFile("song.agentsynth");
    ASSERT_TRUE(project.createDirectory());
    rig.chat->currentProjectFile = [project] { return project; };
    rig.chat->currentProjectName = [] { return juce::String("song"); };
    rig.send("go");
    rig.chat->noteBuiltForTesting("Plan Title");
    EXPECT_EQ(rig.onlyChat().projectPath, project.getFullPathName());
}

// Regression test for FRO2516: a restore re-saved the chat with a re-derived title, so a name the person chose (and a
// pin) would have been lost on the next exchange.
TEST_F(AIChatComponentTest, ANameAndPinTheUserChoseSurviveRestoreAndResaveAndALaterPlanTitle) {
    NamesRig rig;
    rig.send("first words");
    const auto id = rig.onlyChat().id;
    ASSERT_TRUE(LocalHistoryStore::rename(rig.dir, id, "Keep this name"));
    ASSERT_TRUE(LocalHistoryStore::setPinned(rig.dir, id, true));

    // A fresh chat component restores it, then carries on: the next save must write the same name and pin.
    synth::AIChatComponent second(rig.service, rig.props);
    second.setSize(400, 600);
    second.setLocalHistoryDirectoryForTesting(rig.dir);
    second.setHistorySourcesForTesting(std::make_unique<synth::LocalHistorySource>(rig.dir), nullptr);
    second.simulateRestoreConversationForTesting(id, false);
    synth::test::waitUntil([&] { return second.getMessageCountForTesting() >= 2; });
    second.noteBuiltForTesting("A Plan Title");

    LocalConversation loaded;
    ASSERT_TRUE(LocalHistoryStore::get(rig.dir, id, loaded));
    EXPECT_EQ(loaded.title, "Keep this name");
    EXPECT_EQ(loaded.titleSource, LocalHistoryStore::kTitleUser);
    EXPECT_TRUE(loaded.pinned);
    EXPECT_EQ(loaded.projectName, "A Plan Title") << "the project is still recorded";
}

TEST_F(AIChatComponentTest, ARenameOfTheOpenChatFromHistoryIsKeptByItsNextSave) {
    NamesRig rig;
    rig.send("hello");
    rig.chat->simulateHistoryButtonClick();
    rig.chat->renameHistoryForTesting(rig.onlyChat().id, "Renamed");
    rig.send("again");
    const auto saved = rig.onlyChat();
    EXPECT_EQ(saved.title, "Renamed");
    EXPECT_EQ(saved.titleSource, LocalHistoryStore::kTitleUser);
}

TEST_F(AIChatComponentTest, ThePinMenuItemPinsTheChatAndThePinnedRowListsFirst) {
    NamesRig rig;
    rig.send("older chat");
    const auto olderId = rig.onlyChat().id;
    juce::Thread::sleep(20); // distinct save times: the list is newest first
    rig.chat->simulateNewChatForTesting();
    rig.send("newer chat");
    ASSERT_EQ(LocalHistoryStore::list(rig.dir).size(), 2u);

    // The newer chat is on top; pinning the older one lifts it above.
    rig.chat->simulateHistoryButtonClick();
    ASSERT_NE(rig.chat->historyListForTesting(), nullptr);
    EXPECT_EQ(picker::visibleTitlesForTest(*rig.chat->historyListForTesting()).front(), "newer chat");
    rig.chooseMenuItem(1, "Pin to top");
    LocalConversation older;
    ASSERT_TRUE(LocalHistoryStore::get(rig.dir, olderId, older));
    EXPECT_TRUE(older.pinned);
    auto* shown = rig.chat->historyListForTesting();
    EXPECT_EQ(picker::visibleTitlesForTest(*shown).front(), "older chat");
    EXPECT_EQ(picker::listedIdsForTest(*shown).front(), olderId);
    rig.chooseMenuItem(0, "Unpin");
    EXPECT_EQ(picker::visibleTitlesForTest(*rig.chat->historyListForTesting()).front(), "newer chat");
}

TEST_F(AIChatComponentTest, TheDeleteMenuItemRemovesOnlyThatChat) {
    NamesRig rig;
    rig.send("to keep");
    juce::Thread::sleep(20);
    rig.chat->simulateNewChatForTesting();
    rig.send("to delete");
    rig.chooseMenuItem(0, "Delete this chat");
    const auto list = LocalHistoryStore::list(rig.dir);
    ASSERT_EQ(list.size(), 1u);
    EXPECT_EQ(list[0].title, "to keep");
    EXPECT_EQ(picker::visibleTitlesForTest(*rig.chat->historyListForTesting()).size(), 1u);
}

TEST_F(AIChatComponentTest, TheRenameMenuItemEditsInPlaceAndReturnSavesTheNameEscapeKeepsTheOld) {
    NamesRig rig;
    rig.send("first words");
    rig.chooseMenuItem(0, "Rename");
    auto* list = rig.chat->historyListForTesting();
    auto* editor = picker::renameEditorForTest(*list);
    ASSERT_NE(editor, nullptr);
    EXPECT_EQ(editor->getText(), "first words");
    editor->setText("Cancelled name", false);
    picker::finishRenameForTest(*list, false);
    EXPECT_EQ(rig.onlyChat().title, "first words");

    rig.chooseMenuItem(0, "Rename");
    editor = picker::renameEditorForTest(*rig.chat->historyListForTesting());
    ASSERT_NE(editor, nullptr);
    editor->setText("Bass idea", false);
    picker::finishRenameForTest(*rig.chat->historyListForTesting(), true);
    EXPECT_EQ(rig.onlyChat().title, "Bass idea");
    EXPECT_EQ(picker::visibleTitlesForTest(*rig.chat->historyListForTesting()).front(), "Bass idea");
    EXPECT_EQ(picker::renameEditorForTest(*rig.chat->historyListForTesting()), nullptr);
}

// ---- The picker alone: order, second line, menu, keys ----

TEST(ChatHistoryPickerNames, PinnedRowsListFirstEachGroupKeepingItsOrder) {
    std::vector<picker::Entry> entries = {{"a", "A", "1 Dec 2026", {}, false},
                                          {"b", "B", "30 Nov 2026", {}, true},
                                          {"c", "C", "29 Nov 2026", {}, false},
                                          {"d", "D", "28 Nov 2026", {}, true}};
    const auto ordered = picker::orderedEntries(entries);
    ASSERT_EQ(ordered.size(), 4u);
    EXPECT_EQ(ordered[0].id, "b");
    EXPECT_EQ(ordered[1].id, "d");
    EXPECT_EQ(ordered[2].id, "a");
    EXPECT_EQ(ordered[3].id, "c");
    auto list = picker::makePicker(entries, {});
    EXPECT_EQ(picker::visibleTitlesForTest(*list), (std::vector<juce::String>{"B", "D", "A", "C"}));
}

TEST(ChatHistoryPickerNames, TheSecondLineSaysTheProjectThenTheDateAndAChatWithNoProjectShowsTheDateAlone) {
    auto list = picker::makePicker(
        {{"a", "A", "1 Dec 2026", "Acid Two-Step", false}, {"b", "B", "30 Nov 2026", {}, false}}, {});
    const auto details = picker::visibleDatesForTest(*list);
    ASSERT_EQ(details.size(), 2u);
    EXPECT_EQ(details[0], "Acid Two-Step, 1 Dec 2026");
    EXPECT_EQ(details[1], "30 Nov 2026");
}

TEST(ChatHistoryPickerNames, TheRowMenuAndItsHooksFire) {
    juce::String renamedId, renamedTo, pinnedId, deletedId;
    bool pinnedTo = false;
    picker::Hooks hooks;
    hooks.onRename = [&](const juce::String& id, const juce::String& t) { renamedId = id, renamedTo = t; };
    hooks.onPin = [&](const juce::String& id, bool pinned) { pinnedId = id, pinnedTo = pinned; };
    hooks.onDeleteOne = [&](const juce::String& id) { deletedId = id; };
    bool opened = false;
    hooks.onOpen = [&](const juce::String&) { opened = true; };
    auto list = picker::makePicker({{"a", "A", "d", {}, false}, {"b", "B", "d", {}, true}}, hooks);

    auto run = [&](int row, const juce::String& text) {
        auto menu = picker::rowMenuForTest(*list, row);
        juce::PopupMenu::MenuItemIterator it(menu);
        std::vector<juce::String> names;
        while (it.next())
            if (it.getItem().text.isNotEmpty()) {
                names.push_back(it.getItem().text);
                if (it.getItem().text == text)
                    it.getItem().action();
            }
        return names;
    };
    // Rows list pinned first: row 0 is "B" (pinned), row 1 is "A".
    EXPECT_EQ(run(0, "Unpin"), (std::vector<juce::String>{"Rename", "Unpin", "Delete this chat"}));
    EXPECT_EQ(pinnedId, "b");
    EXPECT_FALSE(pinnedTo);
    EXPECT_EQ(run(1, "Pin to top"), (std::vector<juce::String>{"Rename", "Pin to top", "Delete this chat"}));
    EXPECT_EQ(pinnedId, "a");
    EXPECT_TRUE(pinnedTo);
    run(1, "Delete this chat");
    EXPECT_EQ(deletedId, "a");

    run(1, "Rename");
    auto* editor = picker::renameEditorForTest(*list);
    ASSERT_NE(editor, nullptr);
    editor->setText("New name", false);
    picker::finishRenameForTest(*list, true);
    EXPECT_EQ(renamedId, "a");
    EXPECT_EQ(renamedTo, "New name");
    EXPECT_FALSE(opened) << "the menu never opens a chat";
}

TEST(ChatHistoryPickerNames, AnEmptyRenameIsNotSent) {
    bool renamed = false;
    picker::Hooks hooks;
    hooks.onRename = [&](const juce::String&, const juce::String&) { renamed = true; };
    auto list = picker::makePicker({{"a", "A", "d", {}, false}}, hooks);
    EXPECT_TRUE(picker::sendKeyForTest(*list, juce::KeyPress(juce::KeyPress::F2Key)));
    auto* editor = picker::renameEditorForTest(*list);
    ASSERT_NE(editor, nullptr);
    editor->setText("   ", false);
    picker::finishRenameForTest(*list, true);
    EXPECT_FALSE(renamed);
}

TEST(ChatHistoryPickerNames, ShiftF10OpensTheMenuOfTheHighlightedRowAndF2StartsItsRename) {
    picker::Hooks hooks;
    auto list = picker::makePicker({{"a", "A", "d", {}, false}, {"b", "B", "d", {}, false}}, hooks);
    int launched = 0;
    std::optional<juce::Rectangle<int>> anchor;
    picker::menuLauncherForTest() = [&](juce::PopupMenu&, const std::optional<juce::Rectangle<int>>& area) {
        ++launched;
        anchor = area;
    };
    EXPECT_TRUE(picker::sendKeyForTest(*list, juce::KeyPress(juce::KeyPress::downKey)));
    EXPECT_TRUE(
        picker::sendKeyForTest(*list, juce::KeyPress(juce::KeyPress::F10Key, juce::ModifierKeys::shiftModifier, 0)));
    picker::menuLauncherForTest() = nullptr;
    EXPECT_EQ(launched, 1);
    EXPECT_TRUE(anchor.has_value()) << "a keyboard open points at the row";

    EXPECT_TRUE(picker::sendKeyForTest(*list, juce::KeyPress(juce::KeyPress::F2Key)));
    ASSERT_NE(picker::renameEditorForTest(*list), nullptr);
    EXPECT_EQ(picker::renameEditorForTest(*list)->getText(), "B") << "the highlighted (second) row";
}

TEST(ChatHistoryPickerNames, ARightClickAsksForTheMenuAtThePointerAndNeverOpensTheChat) {
    bool opened = false;
    picker::Hooks hooks;
    hooks.onOpen = [&](const juce::String&) { opened = true; };
    auto list = picker::makePicker({{"a", "A", "d", {}, false}}, hooks);
    int launched = 0;
    std::optional<juce::Rectangle<int>> anchor = juce::Rectangle<int>();
    picker::menuLauncherForTest() = [&](juce::PopupMenu&, const std::optional<juce::Rectangle<int>>& area) {
        ++launched;
        anchor = area;
    };
    picker::rightClickRowForTest(*list, 0);
    picker::menuLauncherForTest() = nullptr;
    EXPECT_EQ(launched, 1);
    EXPECT_FALSE(anchor.has_value()) << "a pointer open has no anchor: the menu opens at the pointer";
    EXPECT_FALSE(opened);
}
