// Concern: the library's custom-module rows (card glyph, spoken name, tooltip), the row menu's Export..., and the
// Snippets header's Import... control, reached by mouse and by the menu key.
#include "UI/Library/ModuleLibraryComponent/ModuleLibraryComponent.h"
#include "UI/Library/ModuleLibraryComponent/ModuleLibrarySnippetRow.h"
#include <gtest/gtest.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace {

juce::MouseEvent mouseAt(juce::Component& comp, juce::Point<float> pos, juce::ModifierKeys mods = {}) {
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos, mods, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f,
                            &comp, &comp, juce::Time::getCurrentTime(), pos, juce::Time::getCurrentTime(), 1, false);
}

std::vector<juce::String> itemTexts(const juce::PopupMenu& menu) {
    std::vector<juce::String> texts;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        texts.push_back(it.getItem().text);
    return texts;
}

bool runItem(const juce::PopupMenu& menu, const juce::String& text) {
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (it.getItem().text == text && it.getItem().action) {
            it.getItem().action();
            return true;
        }
    return false;
}

synth::SnippetInfo snippet(const juce::String& name, bool custom) {
    synth::SnippetInfo info;
    info.name = name;
    info.moduleCount = 3;
    info.customModule = custom;
    if (custom)
        info.memberTypes = {"Oscillator", "Filter", "Filter"};
    return info;
}

int entryNamed(const ModuleLibraryComponent& comp, const juce::String& name) {
    for (int i = 0; i < comp.getEntryCount(); ++i)
        if (comp.getEntry(i).text == name)
            return i;
    return -1;
}

} // namespace

TEST(LibraryCustomModuleRow, TheCardGlyphSitsLeftOfTheCountAndOnlyOnACustomModule) {
    const auto plain = synth::ui::snippetRowRects(260, 0, 28, 24, false);
    const auto custom = synth::ui::snippetRowRects(260, 0, 28, 24, true);
    EXPECT_TRUE(plain.card.isEmpty());
    ASSERT_FALSE(custom.card.isEmpty());
    EXPECT_LE(custom.card.getRight(), custom.count.getX());
    EXPECT_LE(custom.label.getRight(), custom.card.getX()) << "a long name truncates before the glyph";
    EXPECT_EQ(custom.badge, plain.badge) << "the Yours badge keeps the sibling rows' place";
    EXPECT_EQ(custom.count, plain.count);
}

TEST(LibraryCustomModuleRow, ALongNameInANarrowSidebarStillLeavesTheLabelAndGlyphApart) {
    const auto r = synth::ui::snippetRowRects(150, 0, 28, 30, true);
    EXPECT_GE(r.label.getWidth(), 0);
    EXPECT_LE(r.label.getRight(), r.card.getX());
    EXPECT_GE(r.card.getX(), 0);
}

TEST(LibraryCustomModuleRow, ItIsSpokenAsNameCustomModuleSnippetAndATooltipListsTheModules) {
    ModuleLibraryComponent comp;
    comp.setSize(260, 900);
    comp.setSnippets({snippet("Wobble Bass", true), snippet("Loose", false)});
    EXPECT_EQ(ModuleLibraryComponent::spokenSnippetName("Wobble Bass", true), "Wobble Bass, custom module, snippet");
    EXPECT_EQ(ModuleLibraryComponent::spokenSnippetName("Loose", false), "Loose, Yours");

    comp.setKeyboardFocusedIndexForTest(entryNamed(comp, "Wobble Bass"));
    EXPECT_TRUE(comp.getAccessibilityValueText().startsWith("Wobble Bass, custom module, snippet, "));
    comp.setKeyboardFocusedIndexForTest(entryNamed(comp, "Loose"));
    EXPECT_TRUE(comp.getAccessibilityValueText().startsWith("Loose, Yours, "));

    const int y = comp.getRowCentreY(entryNamed(comp, "Wobble Bass"));
    comp.mouseMove(mouseAt(comp, {30.0f, (float)y}));
    const auto tip = comp.getTooltip();
    EXPECT_TRUE(tip.contains("Oscillator")) << tip;
    EXPECT_TRUE(tip.contains("Filter x2")) << tip;
}

TEST(LibraryExport, RightClickingARowOffersExportAndDeleteAndExportNamesTheRow) {
    ModuleLibraryComponent comp;
    comp.setSize(260, 900);
    comp.setSnippets({snippet("Wobble Bass", true)});
    std::vector<juce::String> items;
    juce::PopupMenu captured;
    comp.setShowContextMenuHookForTest([&](juce::PopupMenu& menu) {
        items = itemTexts(menu);
        captured = menu;
    });
    juce::String exported;
    comp.onSnippetExportRequested = [&](const juce::String& name) { exported = name; };

    const int y = comp.getRowCentreY(entryNamed(comp, "Wobble Bass"));
    ASSERT_GT(y, 0);
    comp.mouseDown(mouseAt(comp, {30.0f, (float)y}, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier)));
    EXPECT_EQ(items, (std::vector<juce::String>{"Export...", "", "Delete Snippet"}));
    ASSERT_TRUE(runItem(captured, "Export..."));
    EXPECT_EQ(exported, "Wobble Bass");
}

TEST(LibraryImport, ClickingImportOnTheSnippetsHeaderAsksForAFileAndDoesNotFoldTheSection) {
    ModuleLibraryComponent comp;
    comp.setSize(260, 900);
    comp.setSnippets({snippet("Wobble Bass", true)});
    int requested = 0;
    comp.onSnippetImportRequested = [&] { ++requested; };

    const int headerY = comp.getRowCentreY(entryNamed(comp, "Snippets"));
    const auto importRect = synth::ui::snippetImportRect(comp.getWidth(), headerY - 12);
    comp.mouseDown(mouseAt(comp, importRect.getCentre().toFloat()));
    EXPECT_EQ(requested, 1);
    EXPECT_FALSE(comp.isSectionCollapsed("Snippets"));

    comp.mouseDown(mouseAt(comp, {30.0f, (float)headerY}));
    EXPECT_EQ(requested, 1);
    EXPECT_TRUE(comp.isSectionCollapsed("Snippets")) << "the rest of the header still folds the section";
}

TEST(LibraryImport, HoveringImportShowsItsTooltip) {
    ModuleLibraryComponent comp;
    comp.setSize(260, 900);
    const int headerY = comp.getRowCentreY(entryNamed(comp, "Snippets"));
    const auto importRect = synth::ui::snippetImportRect(comp.getWidth(), headerY - 12);
    comp.mouseMove(mouseAt(comp, importRect.getCentre().toFloat()));
    EXPECT_TRUE(comp.getTooltip().contains("snippet file"));
}

TEST(LibraryImport, TheMenuKeyOnTheFocusedSnippetsHeaderOffersImportAndRightClickDoesToo) {
    ModuleLibraryComponent comp;
    comp.setSize(260, 900);
    std::vector<juce::String> items;
    juce::PopupMenu captured;
    comp.setShowContextMenuHookForTest([&](juce::PopupMenu& menu) {
        items = itemTexts(menu);
        captured = menu;
    });
    int requested = 0;
    comp.onSnippetImportRequested = [&] { ++requested; };

    comp.setKeyboardFocusedIndexForTest(entryNamed(comp, "Snippets"));
    ASSERT_TRUE(comp.showContextMenuForKeyboardFocus());
    EXPECT_EQ(items, (std::vector<juce::String>{"Import..."}));
    ASSERT_TRUE(runItem(captured, "Import..."));
    EXPECT_EQ(requested, 1);

    items.clear();
    const int y = comp.getRowCentreY(entryNamed(comp, "Snippets"));
    comp.mouseDown(mouseAt(comp, {30.0f, (float)y}, juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier)));
    EXPECT_EQ(items, (std::vector<juce::String>{"Import..."}));
}

TEST(LibraryImport, OtherHeadersHaveNoMenu) {
    ModuleLibraryComponent comp;
    comp.setSize(260, 900);
    int menus = 0;
    comp.setShowContextMenuHookForTest([&](juce::PopupMenu&) { ++menus; });
    comp.setKeyboardFocusedIndexForTest(entryNamed(comp, "Sources"));
    EXPECT_FALSE(comp.showContextMenuForKeyboardFocus());
    EXPECT_EQ(menus, 0);
}
