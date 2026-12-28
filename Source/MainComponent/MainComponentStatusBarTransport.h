#pragma once

#include <juce_core/juce_core.h>

class MainComponent;

// The status bar's transport buttons (docs/layout/chrome.md#status-bar): each runs the same command as its key, menu
// and MIDI control, and shows the same state as the timeline's button, whether the timeline is open or not.
struct MainComponentStatusBarTransport {
    /** Connects the buttons' clicks, right-click menus, MIDI marks and Tab walk. Once, at setup. */
    static void wire(MainComponent& owner);
    /** Brings the lit states and MIDI marks up to date; from the 10 Hz tick and right after a command. */
    static void sync(MainComponent& owner);
    /** sync(), one message later: behind the posted click of a transport bar button. */
    static void syncAfterClick(MainComponent& owner);
    /** Toggle Looping: the bar's own loop press, then says why when the locators span no range to switch on. */
    static void toggleLoop(MainComponent& owner);
    /** The buttons' tooltips, with the bound key and the MIDI mapping. */
    static void refreshTooltips(MainComponent& owner);
};
