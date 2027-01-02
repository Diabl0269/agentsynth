#pragma once

namespace juce {
class Component;
}

namespace synth::ui {

// Whether focus marks show now, app-wide: the last thing the user did was press a key, not the mouse. A left press
// moves keyboard focus as always, but no focus ring shows until the next key (as :focus-visible does on the web). A
// right press shows the ring at once on what it was on, while its menu is open and after; one on something that takes
// no focus lights nothing. The keys act on the focused control all the while. Every ring painter asks this or
// showsFocusRing (FocusRing.h).
bool focusMarksShown();

// focusMarksShown for a mark drawn because `holder` has keyboard focus. A text field or a combo box always shows its
// own: typing goes there, whatever put the focus on it. `holder` may be null.
bool focusMarksShownOn(const juce::Component* holder);

// Starts the one app-wide watcher of presses and keys (idempotent). Before it runs, focus marks always show.
void installFocusVisible();

// A command that jumps somewhere (to a region, a panel, another module) shows the marks, so the ring says where the
// keys went. Only commands need it: a Cmd or Ctrl shortcut otherwise leaves the marks as they are, unless its key is
// an arrow, Tab, Home, End, Page Up or Page Down.
void revealFocusMarks();

// For an owner whose mouseDown gives the keys to a part of itself or to a neighbour (a morph map's dot, the take a
// header names): a right press then counts as a press on `part`, so its ring shows. Call it inside that mouseDown.
void rightPressIsOn(juce::Component& part);

// Tests: back to the state at launch, focus marks showing.
void resetFocusVisibleForTest();

} // namespace synth::ui
