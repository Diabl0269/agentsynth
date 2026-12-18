// Concern: macOS process settings for a hidden automation run -- no Dock icon, no activation, no App Nap, no window animation.

#include "TestMode/AutomationHiding.h"
#include <juce_core/juce_core.h>

#if JUCE_MAC

#import <AppKit/AppKit.h>

namespace synth::testmode {

// Accessory policy: the process shows no Dock icon or menu bar and macOS never makes it the active app on its own, so
// nothing it does can pull focus from what the user is working in. The activity assertion is held for the process
// lifetime: a process whose windows are all invisible is a candidate for App Nap, which would stretch timers and
// message delivery and slow every scripted step.
void applyHiddenProcessSettingsMac() {
    [NSApplication sharedApplication];
    [NSApp setActivationPolicy:NSApplicationActivationPolicyAccessory];

    static id activity = [[NSProcessInfo processInfo]
        beginActivityWithOptions:(NSActivityUserInitiatedAllowingIdleSystemSleep | NSActivityLatencyCritical)
                          reason:@"Hidden automation run"];
    (void)activity;

    // AppKit animates a window in and out by itself (a fade and a shrink on a worker thread, ~200 ms) -- pointless for a
    // window nobody can see, and a crash at process exit: an animation still running when the process ends touches a
    // window that has already been freed (SIGSEGV in -[_NSWindowTransformAnimation _stopAnimation:withDisplayLink:]).
    // Turning the app's automatic window animations off means no window leaves one running.
    [[NSUserDefaults standardUserDefaults] registerDefaults:@{@"NSAutomaticWindowAnimationsEnabled" : @NO}];
}

} // namespace synth::testmode

#endif
