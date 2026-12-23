#pragma once

// AutomationHiding.h: keeps an automation run (the test-mode app, the Tests binary) off the user's screen.
#include <optional>

namespace synth::testmode {

/** Call once at startup, before the first window exists. Windows made afterwards are invisible and click-through, and
 *  the process never takes focus. On macOS it also drops the Dock icon and keeps the process from being throttled
 *  while hidden. */
void hideAutomationWindows();

/** True once hideAutomationWindows() has run (macOS: windows are invisible; elsewhere nothing is hidden). */
bool automationWindowsAreHidden();

/** A test-mode launch (hidden or --automation-visible): actions that reach the user's own desktop (the file manager,
 *  the clipboard) are recorded, not performed. */
void setAutomationRun(bool active);
bool isAutomationRun();

/** juce::Process::isForegroundProcess(), except that a hidden automation process counts as foreground: it is never
 *  the active app, yet its pop-ups must stay open. */
bool appIsInFront();

/** Test seam: makes appIsInFront() answer `inFront` (true/false), standing in for the app being deactivated; nullopt
 *  puts the real answer back. */
void setAppInFrontForTest(std::optional<bool> inFront);

/** Silences the system alert beep (juce::LookAndFeel::playAlertSound) for the rest of the process. An automation run
 *  calls it so a test that presses outside a modal prompt does not beep at the developer's desk. */
void muteAlertSounds();

/** True once muteAlertSounds() has run (hideAutomationWindows() runs it). */
bool alertSoundsAreMuted();

} // namespace synth::testmode
