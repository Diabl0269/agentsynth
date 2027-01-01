// SidePaneShortcutTests.cpp: the rebindable "toggleSidePane" action (Cmd+Shift+B) -- its default binding
// and registration, that it toggles the pane of the view in use wherever it
// sits, opens a hidden bottom panel first, and is a no-op with no pane to act on.
#include "../../../TestWait.h"
#include "../../Mixer/MixerZonesTestRig.h"
#include "ShortcutManager/AppCommands.h"
#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/DetachablePanelHost/DetachedPanelWindow.h"
#include "UI/Mixer/MixerPanelComponent/MixerPanelComponent.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include <gtest/gtest.h>

namespace {
using Tab = synth::ui::BottomDockComponent::Tab;

juce::KeyPress cmdShiftB() {
    return juce::KeyPress('b', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
}
} // namespace

TEST(SidePaneShortcutTests, TheActionIsRegisteredWithACmdShiftBDefault) {
    ShortcutManager shortcuts;
    EXPECT_EQ(shortcuts.getBinding("toggleSidePane"), cmdShiftB());
    EXPECT_EQ(AppCommands::getCommandForAction("toggleSidePane"), AppCommands::toggleSidePane);
    EXPECT_EQ(ShortcutManager::getActionDescription("toggleSidePane"), "Show/Hide Side Pane");
    EXPECT_NE(shortcuts.getBinding("toggleLibrary"), shortcuts.getBinding("toggleSidePane"))
        << "plain Cmd+B stays the library sidebar";
}

TEST(SidePaneShortcutTests, TheKeyIsBoundToTheActionAndTheActionTogglesTheActiveTabsPane) {
    MixerZonesRig r(1);
    r.mc.showBottomDockTab(Tab::Mixer);
    auto& pane = r.panel->getSidePane();
    ASSERT_TRUE(pane.isOpen());
    ASSERT_TRUE(r.mc.isBottomDockConfiguredVisible());

    // MainComponent::keyPressed resolves the chord through the shortcut table and dispatches the command
    // asynchronously, so the key is checked against the table and the command is invoked directly.
    const auto actions = r.mc.getShortcutManager().getActionsForKeyPress(cmdShiftB());
    EXPECT_TRUE(actions.contains("toggleSidePane"));

    EXPECT_TRUE(r.mc.getCommandManager().invokeDirectly(AppCommands::toggleSidePane, false));
    EXPECT_FALSE(pane.isOpen());
    EXPECT_TRUE(r.mc.isBottomDockConfiguredVisible()) << "hiding the pane never hides the panel";
    EXPECT_TRUE(r.mc.getCommandManager().invokeDirectly(AppCommands::toggleSidePane, false));
    EXPECT_TRUE(pane.isOpen());
}

TEST(SidePaneShortcutTests, ItShowsAHiddenBottomPanelFirstAndLeavesTheOpenPaneOpen) {
    MixerZonesRig r(1);
    r.mc.getBottomDock().setActiveTab(Tab::Mixer);
    ASSERT_FALSE(r.mc.isBottomDockConfiguredVisible()) << "the dock starts closed";
    auto& pane = r.panel->getSidePane();
    ASSERT_TRUE(pane.isOpen());

    r.mc.getCommandManager().invokeDirectly(AppCommands::toggleSidePane, false);
    EXPECT_TRUE(r.mc.isBottomDockConfiguredVisible());
    EXPECT_TRUE(pane.isOpen()) << "the press means 'let me see the pane', so it is not closed as it appears";

    r.mc.getBottomDock().setActiveTab(Tab::Mixer);
    pane.setOpen(false);
    r.mc.simulateToggleBottomPanelClick(); // hide the dock again
    ASSERT_FALSE(r.mc.isBottomDockConfiguredVisible());
    r.mc.getCommandManager().invokeDirectly(AppCommands::toggleSidePane, false);
    EXPECT_TRUE(r.mc.isBottomDockConfiguredVisible());
    EXPECT_TRUE(pane.isOpen()) << "a closed pane is opened along with the panel";
}

TEST(SidePaneShortcutTests, ItIsANoOpWhenTheActiveTabHasNoPane) {
    MixerZonesRig r(1);
    r.mc.getBottomDock().setActiveTab(Tab::MidiRemote);
    auto& dock = r.mc.getBottomDock();
    EXPECT_FALSE(dock.hasActiveSidePane());
    EXPECT_FALSE(dock.toggleActiveSidePane());
    ASSERT_FALSE(r.mc.isBottomDockConfiguredVisible());

    r.mc.getCommandManager().invokeDirectly(AppCommands::toggleSidePane, false);
    EXPECT_FALSE(r.mc.isBottomDockConfiguredVisible()) << "no pane, so nothing to show: the panel stays hidden";
    EXPECT_TRUE(r.panel->getSidePane().isOpen()) << "and the Mixer's pane is untouched";
}

TEST(SidePaneShortcutTests, TheViewMenuOffersShowHideSidePane) {
    MixerZonesRig r(1);
    bool found = false;
    for (const auto& spec : r.mc.getCommandTableForTest())
        if (spec.id == AppCommands::toggleSidePane) {
            found = true;
            EXPECT_EQ(std::string(spec.name), "Show/Hide Side Pane");
            EXPECT_EQ(std::string(spec.category), "View");
        }
    EXPECT_TRUE(found);
}

namespace {
enum class Place { BottomTab, MainArea, OwnPanel, OwnWindow, PanelClosed };
enum class View { Mixer, Timeline };

struct PlacedView {
    View view;
    Place place;
    const char* name;
};

const PlacedView kPlacements[] = {
    {View::Mixer, Place::BottomTab, "mixer in the bottom tab"},
    {View::Mixer, Place::MainArea, "mixer in the main area"},
    {View::Mixer, Place::OwnPanel, "mixer in its own panel"},
    {View::Mixer, Place::OwnWindow, "mixer in its own window"},
    {View::Mixer, Place::PanelClosed, "mixer with the panel closed"},
    {View::Timeline, Place::BottomTab, "timeline in the bottom tab"},
    {View::Timeline, Place::MainArea, "timeline in the main area"},
    {View::Timeline, Place::OwnWindow, "timeline in its own window"},
    {View::Timeline, Place::PanelClosed, "timeline with the panel closed"},
};

// Leaves the dock on the OTHER pane's tab (or closed), so acting on the active tab alone cannot pass by luck.
void place(MixerZonesRig& r, const PlacedView& p) {
    auto& dock = r.mc.getBottomDock();
    const auto tab = p.view == View::Mixer ? Tab::Mixer : Tab::Timeline;
    const auto other = p.view == View::Mixer ? Tab::Timeline : Tab::Mixer;
    r.mc.showBottomDockTab(tab);
    switch (p.place) {
    case Place::BottomTab:
        break;
    case Place::MainArea:
        ASSERT_TRUE(dock.setMainView(tab));
        r.mc.showBottomDockTab(other);
        break;
    case Place::OwnPanel:
        r.mc.getAppPropertiesForTest().getUserSettings()->setValue("mixerPlacement", "ownPanel");
        r.mc.getMixerPlacementControllerForTest().applyPlacementPreference();
        r.mc.showBottomDockTab(other);
        break;
    case Place::OwnWindow:
        (p.view == View::Mixer ? dock.getMixerHost() : dock.getTimelineHost()).setDetached(true);
        r.mc.showBottomDockTab(other);
        break;
    case Place::PanelClosed:
        r.mc.simulateToggleBottomPanelClick();
        break;
    }
}

void resetPlacement(MixerZonesRig& r) {
    r.mc.getBottomDock().getMixerHost().setDetached(false);
    r.mc.getBottomDock().getTimelineHost().setDetached(false);
    r.mc.getAppPropertiesForTest().getUserSettings()->setValue("mixerPlacement", "tab");
    r.mc.getMixerPlacementControllerForTest().applyPlacementPreference();
    r.mc.getBottomDock().setMainView(Tab::Canvas);
}
} // namespace

// The real chord, through whichever window has the keys.
void pressChord(MixerZonesRig& r, const PlacedView& p) {
    const juce::KeyPress chord('b', juce::ModifierKeys::commandModifier | juce::ModifierKeys::shiftModifier, 0);
    if (p.place == Place::OwnWindow) {
        auto& dock = r.mc.getBottomDock();
        auto* window =
            (p.view == View::Mixer ? dock.getMixerHost() : dock.getTimelineHost()).getDetachedWindowForTest();
        ASSERT_NE(window, nullptr);
        EXPECT_TRUE(window->keyPressed(chord));
    } else {
        EXPECT_TRUE(r.mc.keyPressed(chord));
    }
    // The chord posts its command (MainComponent::keyPressed dispatches asynchronously): wait for it, not for a time.
    EXPECT_TRUE(synth::test::flushMessageQueue());
}

// Every placement of the two views that have a pane, each with its pane open and closed and the keys on the view or
// in its pane: the key acts on the pane of that view, and on no other.
TEST(SidePaneShortcutTests, TheKeyTogglesThePaneOfTheViewHoldingTheKeysWhereverItSits) {
    for (const auto& p : kPlacements) {
        for (const bool wasOpen : {true, false}) {
            for (const bool inPane : {false, true}) {
                if (inPane && !wasOpen)
                    continue; // a closed pane cannot hold the keys
                SCOPED_TRACE(juce::String(p.name) + (wasOpen ? ", pane open" : ", pane closed") +
                             (inPane ? ", keys in the pane" : ", keys on the view"));
                MixerZonesRig r(1);
                auto& mixerPane = r.panel->getSidePane();
                auto& timelinePane = r.mc.getTimelinePanel().getSidePane();
                auto& pane = p.view == View::Mixer ? mixerPane : timelinePane;
                auto& otherPane = p.view == View::Mixer ? timelinePane : mixerPane;
                place(r, p);
                pane.setOpen(wasOpen);
                const bool otherWas = otherPane.isOpen();
                juce::Component* holder = p.view == View::Mixer
                                              ? static_cast<juce::Component*>(r.panel)
                                              : static_cast<juce::Component*>(&r.mc.getTimelinePanel());
                if (inPane)
                    holder = p.view == View::Mixer
                                 ? &r.panel->getZonesPaneForTest().getListContentForTest()
                                 : static_cast<juce::Component*>(&r.mc.getTimelinePanel().getRoutingPane());
                // With the panel closed the view is hidden, so its focus is ignored: the press opens the panel.
                r.mc.setFocusedComponentOverrideForTest(holder);

                pressChord(r, p);

                EXPECT_EQ(pane.isOpen(), p.place == Place::PanelClosed ? true : !wasOpen);
                EXPECT_EQ(otherPane.isOpen(), otherWas) << "the other view's pane must not move";
                // Opening the Mixer's pane hands its list the keys (where they land is checked in ui-verify).
                if (p.view == View::Mixer && !wasOpen)
                    EXPECT_FALSE(r.panel->getZonesPaneForTest().getCursorIdForTest().isEmpty());
                r.mc.setFocusedComponentOverrideForTest(nullptr);
                resetPlacement(r);
            }
        }
    }
}

TEST(SidePaneShortcutTests, WithTheKeysElsewhereTheMainAreaViewsPaneIsToggled) {
    MixerZonesRig r(1);
    r.mc.showBottomDockTab(Tab::Mixer);
    ASSERT_TRUE(r.mc.getBottomDock().setMainView(Tab::Mixer));
    r.mc.showBottomDockTab(Tab::Timeline);
    auto& pane = r.panel->getSidePane();
    ASSERT_TRUE(pane.isOpen());
    r.mc.getCommandManager().invokeDirectly(AppCommands::toggleSidePane, false);
    EXPECT_FALSE(pane.isOpen());
    r.mc.getBottomDock().setMainView(Tab::Canvas);
}
