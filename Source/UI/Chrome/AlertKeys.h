#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

/** The keys of a warning or prompt window: Left and Right move the focus ring between the buttons, Return presses the
 *  button that has it, and from anywhere else in the window (a text field) Return presses the default button.
 *
 *  JUCE gives the default button a window-wide Return shortcut, which also clicks it when the key is released, so
 *  Return on a focused "Keep" button would press "Remove" as well. The shortcut is taken away and Return is handled by
 *  whoever holds the keys. A window that asks for text opens in its field, ready to type. Call once, after the last
 * button is added (`PopupMotion::attach` does it for every alert).
 */
void installAlertKeys(juce::AlertWindow& alert);

} // namespace synth::ui
