#pragma once

#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <optional>

// RowTabWalk.h: Tab through the controls of a row that is itself a keyboard stop (an automation lane header, a
// modulator row). Tab is the app's step to its next area, so without this a row's controls are out of the keyboard's
// reach. Message thread only.
namespace synth::ui {

/** Reads the app's Tab and Shift+Tab as they are bound now: true forward, false back, nothing for another key. */
using ReadTabKey = std::function<std::optional<bool>(const juce::KeyPress&)>;

/** Where Tab (or Shift+Tab, `forward` false) takes focus from `current`, the row or something in it: along the
 *  controls in use, and back to the row from the first. Null past either end, where Tab goes on to the next area. */
juce::Component* rowTabTarget(juce::Component& row, juce::Component* current, bool forward);

/** Tab and Shift+Tab for the row's keyPressed, which its controls' unused keys reach too. `readKey` null means the
 *  default keys. False for another key and past either end. */
bool stepRowTab(juce::Component& row, const juce::KeyPress& key, const ReadTabKey& readKey);

} // namespace synth::ui
