// Concern: the transport bar's metronome button and its corner menu: a plain click toggles the click, a corner press
// or a held press opens the options popover (which holds the count-in), a right-click opens only the transport
// buttons' context menu, and the count-in chosen in the popover is kept and named in the button's tooltip.
// docs/timeline/transport.md#metronome-and-count-in
#include "TimelinePanel/TimelinePanelTestEvents.h"
#include "Transport/MetronomeOptions.h"
#include "UI/Chrome/ToolbarButton/SideMenuMark.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Timeline/MetronomeOptionsPanel.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <memory>
#include <vector>

namespace {

using synth::ui::MetronomeOptionsPanel;
using synth::ui::TimelineTransportBar;

const juce::ModifierKeys kLeft(juce::ModifierKeys::leftButtonModifier);
const juce::ModifierKeys kRight(juce::ModifierKeys::rightButtonModifier);

// A settings file of its own, removed afterwards, so a test never reads or writes the developer's preferences.
struct OwnSettings {
    OwnSettings() {
        juce::PropertiesFile::Options options;
        options.applicationName = "MetronomeCornerMenuTest" + juce::Uuid().toString();
        options.filenameSuffix = "test";
        options.storageFormat = juce::PropertiesFile::storeAsXML;
        props.setStorageParameters(options);
    }
    ~OwnSettings() {
        if (auto* settings = props.getUserSettings())
            settings->getFile().deleteFile();
    }
    juce::ApplicationProperties props;
};

// A bar laid out as in the app, with a test launcher that keeps each popover's content and counts the opens.
struct Bar {
    Bar() {
        bar.setSize(700, 34);
        synth::ui::test_hooks::popoverLauncherForTest() = [this](std::unique_ptr<juce::Component> content,
                                                                 juce::Rectangle<int>) -> juce::CallOutBox* {
            panel = dynamic_cast<MetronomeOptionsPanel*>(content.get());
            owned = std::move(content);
            ++opened;
            return nullptr;
        };
    }
    ~Bar() { synth::ui::test_hooks::popoverLauncherForTest() = nullptr; }

    juce::Component& button() { return bar.getMetronomeButton(); }
    juce::Point<float> centre() { return button().getLocalBounds().getCentre().toFloat(); }
    // Inside the lower-right press corner, where the notch sits.
    juce::Point<float> corner() { return {(float)button().getWidth() - 3.0f, (float)button().getHeight() - 3.0f}; }
    // A real press reaches the button and, through its mouse listener, the bar (the context menu's dispatcher).
    void press(juce::Point<float> at, juce::ModifierKeys mods) {
        const auto e = makeClickEvent(button(), at, mods);
        button().mouseDown(e);
        bar.mouseDown(e);
    }
    void release(juce::Point<float> at, juce::ModifierKeys mods) {
        button().mouseUp(makeClickEvent(button(), at, mods));
    }
    void click(juce::Point<float> at, juce::ModifierKeys mods = kLeft) {
        press(at, mods);
        release(at, mods);
    }
    bool lit() { return bar.getMetronomeButton().getToggleState(); }

    TimelineTransportBar bar;
    std::unique_ptr<juce::Component> owned;
    MetronomeOptionsPanel* panel = nullptr;
    int opened = 0;
};

std::vector<juce::String> menuTexts(const juce::PopupMenu& menu) {
    std::vector<juce::String> texts;
    juce::PopupMenu::MenuItemIterator it(menu, true);
    while (it.next())
        if (it.getItem().text.isNotEmpty())
            texts.push_back(it.getItem().text);
    return texts;
}

} // namespace

TEST(MetronomeCornerMenu, APlainClickTogglesTheClickAndOpensNothing) {
    Bar f;
    ASSERT_FALSE(f.lit());
    f.click(f.centre());
    EXPECT_TRUE(f.lit()) << "a click lights the metronome";
    EXPECT_EQ(f.opened, 0);
    EXPECT_FALSE(f.bar.getMetronomeMenuGesture().isHoldPendingForTest()) << "the release cancelled the hold";
    f.click(f.centre());
    EXPECT_FALSE(f.lit());
    EXPECT_EQ(f.opened, 0);
}

TEST(MetronomeCornerMenu, APressOnTheCornerMarkOpensTheOptionsAndDoesNotToggle) {
    Bar f;
    f.press(f.corner(), kLeft);
    EXPECT_EQ(f.opened, 1) << "the corner opens at the press";
    ASSERT_NE(f.panel, nullptr);
    f.release(f.corner(), kLeft);
    EXPECT_EQ(f.opened, 1);
    EXPECT_FALSE(f.lit()) << "the corner opens the menu, it is not a click";
}

TEST(MetronomeCornerMenu, AHeldPressOpensTheOptionsBeforeTheReleaseAndTheReleaseDoesNotToggle) {
    Bar f;
    auto& gesture = f.bar.getMetronomeMenuGesture();
    f.press(f.centre(), kLeft);
    EXPECT_TRUE(gesture.isHoldPendingForTest());
    EXPECT_EQ(f.opened, 0) << "not before the hold time";
    gesture.holdElapsedForTest();
    EXPECT_EQ(f.opened, 1) << "opens on the hold, before any release";
    EXPECT_TRUE(gesture.isHoldGestureDown()) << "the popover's click-away waits for this press to end";
    f.release(f.centre(), kLeft);
    EXPECT_FALSE(gesture.isHoldGestureDown());
    EXPECT_EQ(f.opened, 1);
    EXPECT_FALSE(f.lit()) << "the release after a hold is not a click";
}

TEST(MetronomeCornerMenu, ARightClickOpensOnlyTheContextMenuWhoseOptionsItemOpensTheSamePanel) {
    Bar f;
    juce::PopupMenu captured;
    int menus = 0;
    f.bar.setShowContextMenuHookForTest([&](juce::PopupMenu& menu) {
        captured = menu;
        ++menus;
    });
    for (const auto at : {f.centre(), f.corner()}) {
        f.click(at, kRight);
        EXPECT_EQ(f.opened, 0) << "a right-click never opens the popover as well";
        EXPECT_FALSE(f.lit()) << "a right-click never toggles";
        EXPECT_FALSE(f.bar.getMetronomeMenuGesture().isHoldPendingForTest());
    }
    EXPECT_EQ(menus, 2);
    const auto texts = menuTexts(captured);
    ASSERT_NE(std::find(texts.begin(), texts.end(), "Metronome Options..."), texts.end());
    juce::PopupMenu::MenuItemIterator it(captured, true);
    while (it.next())
        if (it.getItem().text == "Metronome Options..." && it.getItem().action)
            it.getItem().action();
    EXPECT_EQ(f.opened, 1);
    EXPECT_NE(f.panel, nullptr);
    f.bar.setShowContextMenuHookForTest(nullptr);
}

TEST(MetronomeCornerMenu, TheCountInChosenInThePanelIsKeptAndNamedInTheTooltip) {
    OwnSettings settings;
    {
        Bar f;
        f.bar.setApplicationProperties(&settings.props);
        EXPECT_EQ(f.bar.getCountInBars(), 0);
        EXPECT_TRUE(f.bar.getMetronomeButton().getTooltip().contains("Count-in: Off"))
            << f.bar.getMetronomeButton().getTooltip();
        f.bar.openMetronomeOptions();
        ASSERT_NE(f.panel, nullptr);
        auto& countIn = f.panel->getCountInSwitch();
        EXPECT_EQ(countIn.getSelectedIndex(), 0);
        countIn.setSelectedIndex(2, juce::sendNotificationSync);
        EXPECT_EQ(f.bar.getCountInBars(), 2);
        EXPECT_TRUE(f.bar.getMetronomeButton().getTooltip().contains("Count-in: 2 bars"))
            << f.bar.getMetronomeButton().getTooltip();
    }
    {
        Bar f;
        f.bar.setApplicationProperties(&settings.props);
        EXPECT_EQ(f.bar.getCountInBars(), 2) << "the choice is kept in the settings";
        EXPECT_TRUE(f.bar.getMetronomeButton().getTooltip().contains("Count-in: 2 bars"));
        f.bar.openMetronomeOptions();
        ASSERT_NE(f.panel, nullptr);
        EXPECT_EQ(f.panel->getCountInSwitch().getSelectedIndex(), 2) << "the panel opens on the kept choice";
        f.bar.setCountInBars(1);
        EXPECT_EQ(f.panel->getCountInSwitch().getSelectedIndex(), 1) << "the open panel follows a change elsewhere";
    }
}

TEST(MetronomeCornerMenu, TheTooltipNamesBothKeysAndTheCornerAndKeepsAMidiLineLast) {
    Bar f;
    f.bar.setMetronomeShortcuts("T-KEY", "O-KEY");
    const auto tip = f.bar.getMetronomeButton().getTooltip();
    EXPECT_TRUE(tip.startsWith("Metronome click")) << tip;
    EXPECT_TRUE(tip.contains("(T-KEY)")) << tip;
    EXPECT_TRUE(tip.contains("press the corner or hold  (O-KEY)")) << tip;
    EXPECT_EQ(f.bar.getMetronomeButton().getTitle(), "Metronome") << "the screen-reader name is unchanged";
}

// Inside the panel the count-in is one Tab stop between the click sound and the switches, its arrows pick, and it has
// a name and a tip like every other control there.
TEST(MetronomeCornerMenu, TheCountInIsATabStopInThePanelAndItsArrowsPick) {
    Bar f;
    f.bar.openMetronomeOptions();
    ASSERT_NE(f.panel, nullptr);
    auto& panel = *f.panel;
    panel.setBounds(0, 0, MetronomeOptionsPanel::kWidth, panel.getHeight());
    auto& countIn = panel.getCountInSwitch();
    EXPECT_EQ(countIn.getTitle(), "Count-in");
    EXPECT_TRUE(countIn.getTooltip().isNotEmpty());
    EXPECT_TRUE(countIn.getWantsKeyboardFocus());
    EXPECT_TRUE(panel.getLocalBounds().contains(countIn.getBounds())) << "the panel grew to hold it";

    const auto order = panel.createFocusTraverser()->getAllComponents(&panel);
    const auto at = [&](juce::Component* c) { return std::find(order.begin(), order.end(), c) - order.begin(); };
    ASSERT_LT(at(&countIn), (long)order.size()) << "Tab reaches the count-in";
    EXPECT_LT(at(&panel.getSoundSwitch()), at(&countIn));
    EXPECT_LT(at(&countIn), at(&panel.getAccentToggle()));

    EXPECT_TRUE(countIn.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(f.bar.getCountInBars(), 1);
    EXPECT_TRUE(countIn.keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(f.bar.getCountInBars(), 2);
    EXPECT_TRUE(countIn.keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    EXPECT_EQ(f.bar.getCountInBars(), 1);
}
