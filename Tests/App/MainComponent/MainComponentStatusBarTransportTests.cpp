// MainComponentStatusBarTransportTests.cpp -- the status bar's transport buttons against the app: one state with the
// timeline's buttons, their keys, their menus and their MIDI marks, with the timeline closed
// (docs/layout/chrome.md#status-bar).
#include "../../TestWait.h"
#include "../../UI/Layout/KeyboardSweepShell.h"
#include "../../UI/Layout/RealKeyDelivery.h"
#include "AudioEngine/AudioEngine.h"
#include "MainComponent/MainComponentStatusBarTransport.h"
#include "ShortcutManager/AppCommands.h"
#include "Transport/TransportService.h"
#include "UI/Layout/BottomDockComponent/BottomDockComponent.h"
#include "UI/Layout/PopupHost.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineTransportBar.h"
#include <gtest/gtest.h>

namespace {

using synth::test::flushMessageQueue;
using synth::test::waitUntil;

class StatusBarTransportApp : public synth::test::keyboard_sweep::KeyboardDesktopShell {
protected:
    void SetUp() override {
        KeyboardDesktopShell::SetUp();
        if (mc_ == nullptr)
            return;
        if (mc_->isBottomDockConfiguredVisible())
            mc_->toggleBottomPanelFromShortcut();
        transport().setLoop(0.0, 8.0, false);
        mc_->resized();
    }

    synth::TransportService& transport() { return mc_->getAudioEngine().getTransport(); }
    StatusBarComponent& status() { return mc_->getStatusBar(); }
    synth::ui::TimelineTransportBar& bar() { return mc_->getTimelinePanel().getTransportBar(); }

    // The timeline's Loop button reads the transport's published snapshot, which follows the document by one audio
    // block: wait for it (or publish it by hand where no device runs) before the next press.
    void settle() {
        const auto published = [this] {
            const auto doc = transport().getDocumentState();
            const auto snap = transport().getPositionSnapshot();
            return snap.looping == doc.loopEnabled && snap.loopStartPpq == doc.loopStartBeat &&
                   snap.loopEndPpq == doc.loopEndBeat;
        };
        if (!waitUntil(published, 500))
            transport().tick(64);
        ASSERT_TRUE(published());
    }

    // A click posts, the command clicks the timeline's button (posted), and the status bar syncs behind it.
    void click(juce::Button& button) {
        settle();
        button.triggerClick();
        for (int i = 0; i < 3; ++i)
            flushMessageQueue();
    }
    void press(const juce::String& actionId) {
        const auto key = mc_->getShortcutManager().getBinding(actionId);
        ASSERT_TRUE(key.isValid()) << actionId;
        settle();
        juce::Component& target = *mc_;
        synth::test::real_keys::deliver(target, key);
        for (int i = 0; i < 3; ++i)
            flushMessageQueue();
    }
    static juce::StringArray itemsOf(const juce::PopupMenu& menu) {
        juce::StringArray items;
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (!it.getItem().isSeparator)
                items.add(it.getItem().text);
        return items;
    }
    static juce::MouseEvent rightPress(juce::Component& target) {
        const auto now = juce::Time::getCurrentTime();
        return {juce::Desktop::getInstance().getMainMouseSource(),
                {5.0f, 5.0f},
                juce::ModifierKeys::rightButtonModifier,
                1.0f,
                0.0f,
                0.0f,
                0.0f,
                0.0f,
                &target,
                &target,
                now,
                {5.0f, 5.0f},
                now,
                1,
                false};
    }
};

} // namespace

TEST_F(StatusBarTransportApp, TheLoopButtonAndTheLoopKeyAreOneStateWithTheTimelineClosed) {
    ASSERT_FALSE(mc_->isBottomDockConfiguredVisible());
    click(status().getLoopButton());
    EXPECT_TRUE(transport().getDocumentState().loopEnabled);
    EXPECT_TRUE(status().getLoopButton().getToggleState());
    press("transportToggleLoop");
    EXPECT_FALSE(transport().getDocumentState().loopEnabled);
    EXPECT_FALSE(status().getLoopButton().getToggleState());
}

TEST_F(StatusBarTransportApp, TheMetronomeButtonAndItsKeyAreTheTimelinesMetronome) {
    const bool was = bar().getMetronomeButton().getToggleState();
    click(status().getMetronomeButton());
    EXPECT_EQ(bar().getMetronomeButton().getToggleState(), !was);
    EXPECT_EQ(status().getMetronomeButton().getToggleState(), !was);
    press("transportToggleMetronome");
    EXPECT_EQ(bar().getMetronomeButton().getToggleState(), was);
    EXPECT_EQ(status().getMetronomeButton().getToggleState(), was);
}

TEST_F(StatusBarTransportApp, TheRecordButtonShowsWhatTheTimelinesRecordShows) {
    for (int i = 0; i < 2; ++i) {
        click(status().getRecordButton());
        EXPECT_EQ(status().getRecordButton().getToggleState(), bar().getRecordButton().getToggleState()) << i;
    }
}

TEST_F(StatusBarTransportApp, TheTimelinesOwnClickReachesTheStatusBar) {
    mc_->toggleBottomPanelFromShortcut();
    mc_->resized();
    const bool metronome = bar().getMetronomeButton().getToggleState();
    click(bar().getLoopButton());
    click(bar().getMetronomeButton());
    EXPECT_TRUE(waitUntil([&] {
        return status().getLoopButton().getToggleState() &&
               status().getMetronomeButton().getToggleState() == !metronome;
    })) << "the next poll";
    click(bar().getMetronomeButton());
}

// Regression test for FRO3336: the loop can change with the timeline closed, where the timeline's Loop light is stale.
TEST_F(StatusBarTransportApp, LoopFollowsTheTransportWhileTheTimelinesLightIsStale) {
    transport().setLoop(0.0, 8.0, true);
    EXPECT_TRUE(waitUntil([&] { return status().getLoopButton().getToggleState(); }));
    transport().setLoop(0.0, 8.0, false);
    EXPECT_TRUE(waitUntil([&] { return !status().getLoopButton().getToggleState(); }));
}

TEST_F(StatusBarTransportApp, LoopWithNoRangeStaysOffAndSaysWhy) {
    transport().setLoop(2.0, 2.0, false);
    click(status().getLoopButton());
    EXPECT_FALSE(status().getLoopButton().getToggleState());
    EXPECT_EQ(status().getDisplayedMessageForTest(),
              "Set a loop range first: drag along the top of the timeline's ruler");
}

TEST_F(StatusBarTransportApp, ARightClickShowsTheTimelineButtonsMenu) {
    std::vector<juce::StringArray> menus;
    bar().setShowContextMenuHookForTest([&](juce::PopupMenu& menu) { menus.push_back(itemsOf(menu)); });
    mc_->toggleBottomPanelFromShortcut();
    mc_->resized();
    const std::array<std::pair<juce::Button*, juce::Button*>, 4> pairs{
        {{&status().getTransportButton(), &bar().getPlayStopButton()},
         {&status().getRecordButton(), &bar().getRecordButton()},
         {&status().getLoopButton(), &bar().getLoopButton()},
         {&status().getMetronomeButton(), &bar().getMetronomeButton()}}};
    for (const auto& [mine, theirs] : pairs) {
        menus.clear();
        static_cast<juce::Component*>(mine)->mouseDown(rightPress(*mine));
        bar().mouseDown(rightPress(*theirs));
        ASSERT_EQ(menus.size(), 2u) << mine->getTitle();
        EXPECT_EQ(menus[0], menus[1]) << mine->getTitle();
        EXPECT_FALSE(menus[0].isEmpty());
    }
    bar().setShowContextMenuHookForTest(nullptr);
}

TEST_F(StatusBarTransportApp, MetronomeOptionsOpenFromTheStatusBarsButton) {
    bar().setShowContextMenuHookForTest([](juce::PopupMenu& menu) {
        for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
            if (it.getItem().text == "Metronome Options...") {
                it.getItem().action();
                return;
            }
    });
    auto& button = status().getMetronomeButton();
    const bool was = button.getToggleState();
    // Where it grows from, read off the launch: the test window can be taller than a CI machine's screen, and a popover
    // for a button below the screen's edge is moved up onto the screen.
    juce::Rectangle<int> grownFrom;
    synth::ui::test_hooks::popoverLauncherForTest() = [&](std::unique_ptr<juce::Component>, juce::Rectangle<int> area) {
        grownFrom = area;
        return static_cast<juce::CallOutBox*>(nullptr);
    };
    static_cast<juce::Component&>(button).mouseDown(rightPress(button));
    flushMessageQueue();
    synth::ui::test_hooks::popoverLauncherForTest() = nullptr;
    EXPECT_EQ(grownFrom, button.getScreenBounds()) << "it grows from the status bar's button, not the timeline's";
    ASSERT_EQ(bar().getOpenMetronomeOptions(), nullptr);

    static_cast<juce::Component&>(button).mouseDown(rightPress(button));
    flushMessageQueue();
    ASSERT_NE(bar().getOpenMetronomeOptions(), nullptr);
    EXPECT_EQ(button.getToggleState(), was);
    static_cast<juce::Component&>(button).mouseDown(rightPress(button)); // the same request again closes it
    EXPECT_TRUE(waitUntil([&] { return bar().getOpenMetronomeOptions() == nullptr; }));
    bar().setShowContextMenuHookForTest(nullptr);
}

TEST_F(StatusBarTransportApp, AMidiMappingShowsOnTheButtonsWithTheTimelineClosed) {
    const auto plain = status().getLoopButton().getTooltip();
    bar().onQueryMidiMappingsForActions = [] {
        return std::map<juce::String, juce::String>{{"transportToggleLoop", "CC 20 on Launchkey"}};
    };
    EXPECT_TRUE(waitUntil([&] { return status().getLoopButton().getTooltip().contains("MIDI: CC 20"); }));
    bar().onQueryMidiMappingsForActions = [] { return std::map<juce::String, juce::String>{}; };
    EXPECT_TRUE(waitUntil([&] { return status().getLoopButton().getTooltip() == plain; }));
}

// The poll runs ten times a second whether or not anything changed: one mapping query per poll, none per button.
TEST_F(StatusBarTransportApp, OnePollAsksForTheMidiMappingsOnce) {
    int queries = 0;
    bar().onQueryMidiMappingsForActions = [&queries] {
        ++queries;
        return std::map<juce::String, juce::String>{{"transportToggleLoop", "CC 20"}};
    };
    MainComponentStatusBarTransport::sync(*mc_);
    EXPECT_EQ(queries, 1);
    MainComponentStatusBarTransport::sync(*mc_);
    EXPECT_EQ(queries, 2);
    bar().onQueryMidiMappingsForActions = nullptr; // `queries` dies here and the app's timer keeps polling
}

TEST_F(StatusBarTransportApp, TheMuteButtonLightsWhileTheMasterIsMuted) {
    auto& button = status().getMasterMuteButton();
    EXPECT_EQ(button.currentGlyph(), synth::theme::Glyph::Mute);
    click(button);
    EXPECT_TRUE(mc_->getAudioEngine().isMasterMuted());
    EXPECT_TRUE(button.getToggleState());
    EXPECT_EQ(button.getTooltip(), "Unmute master");
    EXPECT_EQ(button.getTitle(), "Mute master");
    click(button);
    EXPECT_FALSE(mc_->getAudioEngine().isMasterMuted());
    EXPECT_FALSE(button.getToggleState());
    EXPECT_EQ(button.getTooltip(), "Mute master");
}

// One rule for Space on both bars: a focused button answers it (SpaceClaimingButton) and playback does not.
TEST_F(StatusBarTransportApp, SpaceOnAFocusedLoopButtonPressesItOnBothBars) {
    mc_->toggleBottomPanelFromShortcut();
    mc_->resized();
    const juce::KeyPress space(juce::KeyPress::spaceKey);
    for (juce::Button* button :
         {static_cast<juce::Button*>(&status().getLoopButton()), static_cast<juce::Button*>(&bar().getLoopButton())}) {
        settle();
        const bool looping = transport().getDocumentState().loopEnabled;
        EXPECT_TRUE(static_cast<juce::Component*>(button)->keyPressed(space))
            << "consumed, so it never reaches play/stop";
        for (int i = 0; i < 3; ++i)
            flushMessageQueue();
        EXPECT_NE(transport().getDocumentState().loopEnabled, looping);
        EXPECT_FALSE(transport().getPositionSnapshot().playing);
    }
}

TEST_F(StatusBarTransportApp, TooltipsCarryTheBoundKeyAndFollowARebind) {
    auto& shortcuts = mc_->getShortcutManager();
    const auto before = shortcuts.getBinding("transportRecord");
    EXPECT_TRUE(status().getRecordButton().getTooltip().startsWith("Record"));
    EXPECT_TRUE(status().getMetronomeButton().getTooltip().containsIgnoreCase("right-click"));
    const juce::KeyPress chord(juce::KeyPress::F5Key,
                               juce::ModifierKeys(juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::altModifier),
                               0);
    shortcuts.setBinding("transportRecord", chord);
    shortcuts.saveToProperties(); // as the Settings tab does after every rebind
    EXPECT_TRUE(waitUntil([&] { return status().getRecordButton().getTooltip().contains("F5"); }));
    shortcuts.setBinding("transportRecord", before);
    shortcuts.saveToProperties();
}

// Tab walks the four buttons and mute, and only then goes on to the next area.
TEST_F(StatusBarTransportApp, TheBarIsATabStopThatWalksItsButtons) {
    ASSERT_TRUE(mc_->getFocusRegionsForTest().focusRegionById("statusBar"));
    if (!status().getTransportButton().hasKeyboardFocus(false))
        GTEST_SKIP() << "the headless window cannot hold keyboard focus";
    const juce::KeyPress tab(juce::KeyPress::tabKey);
    const auto stops = status().getKeyboardStops();
    for (int i = 1; i < (int)stops.size(); ++i) {
        ASSERT_TRUE(status().keyPressed(tab));
        EXPECT_TRUE(stops[(size_t)i]->hasKeyboardFocus(false)) << i;
    }
    EXPECT_FALSE(status().keyPressed(tab)) << "past the last stop the app's own Tab moves on";
}
