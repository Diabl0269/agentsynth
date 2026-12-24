// The AI panel's title bar: its layout against the message list, its tooltips and keys, the History list that opens
// under its button, and its look in every theme. Layout and theme checks are the guards for bug kinds layout-overlap
// and theme-sweep.
#include "../../../TestWait.h"
#include "../../Layout/MainPopoverKeys.h"
#include "../../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "../../Theme/ThemeSweep/ThemeSweepToolbarHelpers.h"
#include "AIChatComponentTestFixture.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Theme/IconGlyphs.h"

namespace {

constexpr int kChromeGapPx = 8;

juce::Viewport* findViewport(juce::Component& root) {
    for (auto* child : root.getChildren())
        if (auto* vp = dynamic_cast<juce::Viewport*>(child))
            return vp;
    return nullptr;
}

struct BarRig {
    BarRig() {
        service.setProvider(std::make_unique<MockChatProvider>());
        juce::PropertiesFile::Options options;
        options.applicationName = "AIChatTitleBarTest";
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
        chat = std::make_unique<synth::AIChatComponent>(service, props);
        historyDir = juce::File::getSpecialLocation(juce::File::tempDirectory)
                         .getChildFile("title-bar-" + juce::Uuid().toString());
        chat->setLocalHistoryDirectoryForTesting(historyDir);
        chat->setSize(600, 600);
    }
    ~BarRig() { historyDir.deleteRecursively(); }

    juce::File historyDir;
    AudioEngine engine;
    synth::AIIntegrationService service{engine.getGraph()};
    juce::ApplicationProperties props;
    std::unique_ptr<synth::AIChatComponent> chat;
};

} // namespace

TEST_F(AIChatComponentTest, TitleBarSitsAboveTheMessageListWithTheChromeGapAtEverySize) {
    for (const auto size : {juce::Point<int>(320, 400), juce::Point<int>(420, 600), juce::Point<int>(900, 800)}) {
        BarRig rig;
        rig.chat->setSize(size.x, size.y);
        auto& bar = rig.chat->getTitleBar();
        auto* viewport = findViewport(*rig.chat);
        ASSERT_NE(viewport, nullptr);
        EXPECT_EQ(bar.getHeight(), synth::AIChatTitleBar::kHeight);
        EXPECT_GE(viewport->getY() - bar.getBottom(), kChromeGapPx) << size.x << "x" << size.y;
        for (auto* b : {&bar.newChatButton(), &bar.historyButton(), &bar.exportButton()}) {
            EXPECT_EQ(b->getWidth(), synth::AIChatTitleBar::kButtonSize);
            EXPECT_EQ(b->getHeight(), synth::AIChatTitleBar::kButtonSize);
            EXPECT_TRUE(bar.getLocalBounds().contains(b->getBounds()));
        }
        EXPECT_LT(bar.newChatButton().getRight(), bar.historyButton().getX());
        EXPECT_LT(bar.historyButton().getRight(), bar.exportButton().getX());
        EXPECT_LE(bar.usageSlotBounds().getRight(), bar.newChatButton().getX());
    }
}

TEST_F(AIChatComponentTest, TitleBarIconsEachHaveANameAndTheirShortcutInTheTooltip) {
    BarRig rig;
    ShortcutManager keys;
    rig.chat->setShortcutManager(&keys);
    auto& bar = rig.chat->getTitleBar();
    struct Row {
        synth::ui::IconButton* button;
        const char* name;
        const char* action;
    };
    const Row rows[] = {{&bar.newChatButton(), "New chat", synth::AIChatTitleBar::kNewChatAction},
                        {&bar.historyButton(), "History", synth::AIChatTitleBar::kHistoryAction},
                        {&bar.exportButton(), "Export chat", synth::AIChatTitleBar::kExportAction}};
    for (const auto& row : rows) {
        EXPECT_EQ(row.button->getTitle(), row.name);
        const auto hint = shortcutHintFor(&keys, row.action, {});
        ASSERT_FALSE(hint.isEmpty()) << row.action;
        EXPECT_TRUE(row.button->getTooltip().startsWith(row.name)) << row.name;
        EXPECT_TRUE(row.button->getTooltip().contains(hint)) << row.name << ": " << row.button->getTooltip();
        row.button->setEnabled(true);
        EXPECT_TRUE(row.button->getWantsKeyboardFocus());
    }
    keys.setBinding(synth::AIChatTitleBar::kNewChatAction,
                    juce::KeyPress('j', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier, 0));
    EXPECT_TRUE(bar.newChatButton().getTooltip().containsIgnoreCase("j")) << bar.newChatButton().getTooltip();
    rig.chat->setShortcutManager(nullptr);
}

TEST(AIChatTitleBarShortcuts, EachDefaultKeyIsBoundToItsOwnActionAloneOnBothPlatforms) {
    for (const auto platform : {ShortcutManager::DefaultsPlatform::Mac, ShortcutManager::DefaultsPlatform::Other}) {
        ShortcutManager keys;
        keys.setDefaultsPlatform(platform);
        for (const auto* id : {synth::AIChatTitleBar::kNewChatAction, synth::AIChatTitleBar::kHistoryAction,
                               synth::AIChatTitleBar::kExportAction}) {
            const auto key = keys.getBinding(id);
            ASSERT_TRUE(key.isValid()) << id;
            const auto owners = keys.getActionsForKeyPress(key);
            EXPECT_EQ(owners.size(), 1) << id << " shares its key with " << owners.joinIntoString(", ");
            EXPECT_EQ(owners[0], juce::String(id));
        }
    }
    ShortcutManager other;
    other.setDefaultsPlatform(ShortcutManager::DefaultsPlatform::Other);
    EXPECT_EQ(other.getBinding(synth::AIChatTitleBar::kExportAction).getKeyCode(), (int)'x');
}

TEST_F(AIChatComponentTest, TitleBarShortcutsRunTheirActionsAndIgnoreOtherKeys) {
    BarRig rig;
    ShortcutManager keys;
    rig.chat->setShortcutManager(&keys);
    auto& bar = rig.chat->getTitleBar();
    int newChats = 0, histories = 0, exports = 0;
    bar.setExportEnabled(true);
    bar.onNewChat = [&] { ++newChats; };
    bar.onHistory = [&] { ++histories; };
    bar.onExport = [&] { ++exports; };
    EXPECT_TRUE(bar.handleShortcut(keys.getBinding(synth::AIChatTitleBar::kNewChatAction)));
    EXPECT_TRUE(bar.handleShortcut(keys.getBinding(synth::AIChatTitleBar::kHistoryAction)));
    EXPECT_TRUE(bar.handleShortcut(keys.getBinding(synth::AIChatTitleBar::kExportAction)));
    EXPECT_FALSE(bar.handleShortcut(juce::KeyPress('q')));
    EXPECT_EQ(newChats, 1);
    EXPECT_EQ(histories, 1);
    EXPECT_EQ(exports, 1);
    rig.chat->setShortcutManager(nullptr);
}

TEST_F(AIChatComponentTest, HistoryListOpensUnderItsButtonNeverOverItAndTheButtonStaysLitWhileOpen) {
    BarRig rig;
    main_popover::Capture capture(*rig.chat);
    auto& bar = rig.chat->getTitleBar();
    EXPECT_FALSE(bar.isHistoryLit());
    bar.historyButton().triggerClick();
    ASSERT_TRUE(synth::test::waitUntil([&] { return capture.opens == 1; }, 2000, 5));
    EXPECT_EQ(capture.lastArea, bar.historyButton().getScreenBounds());
    EXPECT_TRUE(bar.isHistoryLit());
    capture.closeNow();
    EXPECT_FALSE(bar.isHistoryLit()) << "the lit state clears when the list goes away";
}

TEST(AIChatTitleBarGlyphs, NewGlyphsDrawInkInsideTheirSquare) {
    using synth::theme::Glyph;
    juce::MessageManager::getInstance();
    for (const auto icon : {Glyph::Plus, Glyph::Clock, Glyph::Export, Glyph::Send, Glyph::Person, Glyph::Retry,
                            Glyph::Note, Glyph::Reply, Glyph::ReplyAdd, Glyph::Edit, Glyph::Sync}) {
        juce::Image image(juce::Image::ARGB, 14, 14, true, juce::SoftwareImageType());
        {
            juce::Graphics g(image);
            synth::theme::paintGlyph(g, icon, juce::Rectangle<float>(0, 0, 14, 14), juce::Colours::white);
        }
        int ink = 0;
        for (int y = 0; y < 14; ++y)
            for (int x = 0; x < 14; ++x)
                if (image.getPixelAt(x, y).getAlpha() > 100)
                    ++ink;
        EXPECT_GT(ink, 10) << static_cast<int>(icon);
        EXPECT_LT(ink, 150) << static_cast<int>(icon);
    }
}

TEST_F(AIChatComponentTest, TitleBarIsReadableInEveryTheme) {
    using namespace synth::test::theme_sweep;
    const auto themes = sweepThemes();
    for (size_t i = 0; i < themes.size(); ++i) {
        ThemedRoot env(themes[i], otherTheme(themes, i));
        auto* bar = new synth::AIChatTitleBar();
        env.root.addAndMakeVisible(bar);
        bar->setBounds(0, 0, 400, synth::AIChatTitleBar::kHeight);
        const auto& colours = themes[i].colors;
        const auto panel = colours.bg1;
        const auto unlit = renderToImage(*bar);
        writeSweepPng("ai-title-bar", themes[i].id, unlit);
        bar->setExportEnabled(true);
        bar->setHistoryLit(true);
        const auto lit = renderToImage(*bar);
        writeSweepPng("ai-title-bar-lit", themes[i].id, lit);
        const auto area = bar->historyButton().getBounds();
        bool differs = false;
        for (int y = area.getY(); y < area.getBottom() && !differs; ++y)
            for (int x = area.getX(); x < area.getRight(); ++x)
                if (unlit.getPixelAt(x, y) != lit.getPixelAt(x, y)) {
                    differs = true;
                    break;
                }
        EXPECT_TRUE(differs) << themes[i].id << ": lit History looks like unlit";
        EXPECT_GE(contrastRatio(colours.textPrimary, panel), kMinTextContrast) << themes[i].id << ": name";
        EXPECT_GE(contrastRatio(colours.textMuted, panel), 3.0) << themes[i].id << ": icons";
    }
}
