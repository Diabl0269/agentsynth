// A sound row's context menu: a right-click opens it, what each item does, and what is greyed (Shift+F10 is in
// KeyboardContextMenuTests.cpp). The menu,
// Finder and the clipboard are replaced by the view's test seams, so nothing here opens or overwrites anything.
#include "../../../SoundBrowser/SoundBrowserTestKit.h"
#include "SoundBrowser/SoundPreviewPlayer.h"
#include "TestMode/AutomationHiding.h"
#include "UI/Library/SoundBrowser/SoundBrowserComponent.h"
#include "UI/Library/SoundBrowser/SoundBrowserText.h"
#include <gtest/gtest.h>

using namespace sound_browser_test;
using synth::ui::SoundBrowserComponent;
using Action = SoundBrowserComponent::SoundAction;

namespace {

struct MenuRig {
    TempTree tree;
    synth::soundbrowser::SoundLists lists;
    std::unique_ptr<synth::soundbrowser::SoundIndex> index;
    synth::soundbrowser::SoundPreviewPlayer player;
    std::unique_ptr<SoundBrowserComponent> view;
    juce::File snare = tree.packs.getChildFile("core/Drums/snare_tight.wav");
    juce::File revealed;
    juce::String copied;
    int menus = 0, activations = 0;
    juce::PopupMenu menu;
    std::optional<juce::Rectangle<int>> anchor;
    std::function<void(int)> pick;

    explicit MenuRig(const juce::String& place = "core", const juce::String& folder = "Drums") {
        tree.fill();
        index = makeIndex(tree);
        scanAndWait(*index);
        player.prepare(48000.0, 512);
        view = std::make_unique<SoundBrowserComponent>(*index, lists);
        view->setSize(300, 900);
        view->setPreviewPlayer(&player);
        view->setRevealForTest([this](const juce::File& f) { revealed = f; });
        view->setClipboardForTest([this](const juce::String& s) { copied = s; });
        view->setSoundMenuHookForTest(
            [this](juce::PopupMenu& m, std::optional<juce::Rectangle<int>> a, std::function<void(int)> p) {
                ++menus;
                menu = m;
                anchor = a;
                pick = std::move(p);
            });
        view->onSoundActivated = [this](const synth::soundbrowser::SoundEntry&) { ++activations; };
        view->showLocation(place, folder);
        view->completeListAnimationForTest();
    }
    int rowOf(const juce::String& text) const {
        for (size_t i = 0; i < view->getRows().size(); ++i)
            if (view->getRows()[i].text == text)
                return (int)i;
        return -1;
    }
    juce::MouseEvent rightAt(int row, int dx = 0) const {
        const auto down = view->getRowBounds(row).getCentre().toFloat();
        return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), down.translated((float)dx, 0.0f),
                                juce::ModifierKeys(juce::ModifierKeys::rightButtonModifier), 0, 0, 0, 0, 0, view.get(),
                                view.get(), juce::Time::getCurrentTime(), down, juce::Time::getCurrentTime(), 1,
                                dx != 0);
    }
};

std::vector<juce::PopupMenu::Item> itemsOf(const juce::PopupMenu& menu) {
    std::vector<juce::PopupMenu::Item> items;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        if (!it.getItem().isSeparator)
            items.push_back(it.getItem());
    return items;
}

juce::String labelsOf(const juce::PopupMenu& menu) {
    juce::StringArray labels;
    for (const auto& item : itemsOf(menu))
        labels.add(item.text);
    return labels.joinIntoString("|");
}

int idOf(Action action) { return (int)action + 1; }

} // namespace

TEST(SoundBrowserSoundMenu, ARightClickOpensTheMenuAndNeitherDragsNorActivates) {
    MenuRig rig;
    rig.view->setPreviewSettings(false, -6.0f);
    const int row = rig.rowOf("snare_tight");
    ASSERT_GE(row, 0);
    rig.view->mouseDown(rig.rightAt(row));
    EXPECT_EQ(rig.menus, 1);
    EXPECT_EQ(rig.view->getSelectedIndex(), row);
    EXPECT_FALSE(rig.anchor.has_value()) << "a right-click opens at the pointer";
    EXPECT_EQ(labelsOf(rig.menu),
              "Show in " + synth::ui::fileManagerName() + "|Copy path|Add to favourites|Play preview");
    const auto items = itemsOf(rig.menu);
    ASSERT_EQ(items.size(), 4u);
    EXPECT_EQ(items[2].shortcutKeyDescription, "F");
    EXPECT_TRUE(items[3].shortcutKeyDescription.isNotEmpty());
    for (const auto& item : items)
        EXPECT_TRUE(item.isEnabled) << item.text;

    rig.view->mouseDrag(rig.rightAt(row, 40));
    EXPECT_FALSE(rig.view->isSoundDragging());
    rig.view->mouseDoubleClick(rig.rightAt(row));
    EXPECT_EQ(rig.activations, 0);
}

TEST(SoundBrowserSoundMenu, OtherRowsHaveNoSoundMenu) {
    MenuRig rig("", "");
    ASSERT_FALSE(rig.view->getRows().empty());
    EXPECT_EQ(rig.view->buildSoundMenu(0).getNumItems(), 0);
    EXPECT_EQ(rig.view->buildSoundMenu(-1).getNumItems(), 0);
    EXPECT_FALSE(rig.view->applySoundAction(0, Action::CopyPath));
}

TEST(SoundBrowserSoundMenu, PickingShowInFinderAndCopyPathUsesTheFile) {
    MenuRig rig;
    rig.view->mouseDown(rig.rightAt(rig.rowOf("snare_tight")));
    ASSERT_TRUE(rig.pick);
    rig.pick(idOf(Action::ShowInFinder));
    EXPECT_EQ(rig.revealed, rig.snare);
    rig.pick(idOf(Action::CopyPath));
    EXPECT_EQ(rig.copied, rig.snare.getFullPathName());
}

TEST(SoundBrowserSoundMenu, TheFavouriteItemAddsAndRemovesAndTheSelectionLandsOnANeighbour) {
    MenuRig rig;
    const int row = rig.rowOf("snare_tight");
    EXPECT_TRUE(rig.view->applySoundAction(row, Action::ToggleFavourite));
    EXPECT_TRUE(rig.lists.isFavourite(rig.snare.getFullPathName()));

    rig.view->showLocation(SoundBrowserComponent::kFavouritesId, {});
    rig.view->completeListAnimationForTest();
    const int favourite = rig.rowOf("snare_tight");
    ASSERT_GE(favourite, 0);
    EXPECT_TRUE(labelsOf(rig.view->buildSoundMenu(favourite)).contains("Remove from favourites"));
    EXPECT_TRUE(rig.view->applySoundAction(favourite, Action::ToggleFavourite));
    EXPECT_FALSE(rig.lists.isFavourite(rig.snare.getFullPathName()));
    EXPECT_EQ(rig.rowOf("snare_tight"), -1);
}

TEST(SoundBrowserSoundMenu, ThePreviewItemPlaysTheRightClickedSound) {
    MenuRig rig;
    const int row = rig.rowOf("snare_tight");
    EXPECT_TRUE(rig.view->applySoundAction(row, Action::TogglePreview));
    EXPECT_EQ(rig.view->getSelectedIndex(), row);
    ASSERT_TRUE(rig.player.waitForDecodeForTests(5000));
}

TEST(SoundBrowserSoundMenu, ARightClickThatAutoPlaysOffersStopAndStopsEvenBeforeTheSoundSounds) {
    MenuRig rig;
    rig.view->setPreviewSettings(true, -6.0f);
    rig.view->mouseDown(rig.rightAt(rig.rowOf("snare_tight")));
    EXPECT_EQ(itemsOf(rig.menu).back().text, "Stop preview");
    rig.pick(idOf(Action::TogglePreview));
    ASSERT_TRUE(rig.player.waitForDecodeForTests(5000));
    juce::AudioBuffer<float> buffer(2, 512);
    synth::BlockTimeInfo info;
    info.sampleRate = 48000.0;
    info.numSamples = 512;
    info.loopWrapSample = -1;
    for (int i = 0; i < 4; ++i)
        rig.player.process(buffer, 2, info);
    EXPECT_FALSE(rig.player.isPlaying());
}

TEST(SoundBrowserSoundMenu, AMissingFileGreysFinderAndPreviewButKeepsCopyAndFavourite) {
    MenuRig rig;
    const int row = rig.rowOf("snare_tight");
    ASSERT_TRUE(rig.snare.deleteFile());
    const auto items = itemsOf(rig.view->buildSoundMenu(row));
    ASSERT_EQ(items.size(), 4u);
    EXPECT_EQ(items[0].text, "Show in " + synth::ui::fileManagerName() + " (file not found)");
    EXPECT_FALSE(items[0].isEnabled);
    EXPECT_TRUE(items[1].isEnabled);
    EXPECT_TRUE(items[2].isEnabled);
    EXPECT_FALSE(items[3].isEnabled);
    EXPECT_FALSE(rig.view->applySoundAction(row, Action::ShowInFinder));
    EXPECT_FALSE(rig.view->applySoundAction(row, Action::TogglePreview));
    EXPECT_EQ(rig.revealed, juce::File());
}

TEST(SoundBrowserSoundMenu, AnInstrumentHasNoPreview) {
    MenuRig rig("core", "Piano");
    const int row = rig.rowOf("upright");
    ASSERT_GE(row, 0);
    const auto items = itemsOf(rig.view->buildSoundMenu(row));
    ASSERT_EQ(items.size(), 4u);
    EXPECT_TRUE(items[0].isEnabled);
    EXPECT_FALSE(items[3].isEnabled);
    EXPECT_FALSE(rig.view->applySoundAction(row, Action::TogglePreview));
}

TEST(SoundBrowserSoundMenu, ATestModeRunRecordsInsteadOfReachingTheDesktop) {
    MenuRig rig;
    rig.view->setRevealForTest(nullptr);
    rig.view->setClipboardForTest(nullptr);
    synth::testmode::setAutomationRun(true);
    const int row = rig.rowOf("snare_tight");
    rig.view->mouseDown(rig.rightAt(row));
    juce::DynamicObject open;
    rig.view->addTestModeState(open);
    EXPECT_TRUE((bool)open.getProperty("soundMenuOpen"));
    rig.pick(0); // dismissed
    EXPECT_TRUE(rig.view->applySoundAction(row, Action::ShowInFinder));
    EXPECT_TRUE(rig.view->applySoundAction(row, Action::CopyPath));
    synth::testmode::setAutomationRun(false);

    juce::DynamicObject state;
    rig.view->addTestModeState(state);
    EXPECT_FALSE((bool)state.getProperty("soundMenuOpen"));
    EXPECT_EQ(state.getProperty("lastRevealedPath").toString(), rig.snare.getFullPathName());
    EXPECT_EQ(state.getProperty("lastCopiedText").toString(), rig.snare.getFullPathName());
}
