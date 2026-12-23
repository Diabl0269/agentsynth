#pragma once

#include "ShortcutManager/ShortcutManager.h"
#include <juce_gui_basics/juce_gui_basics.h>

// DeleteTrackKey.h: the "delete this track" key shared by the timeline row and the mixer strip (action id
// timelineDeleteFocusedTrack, so one rebind covers both).
namespace synth::ui {

inline juce::KeyPress defaultDeleteTrackKey() {
    return juce::KeyPress(juce::KeyPress::backspaceKey, juce::ModifierKeys::noModifiers, 0);
}

/** True when `key` asks to delete the focused track. One binding holds one key, so while it is still the default
 *  (plain Backspace) the plain Delete key counts too; a rebind replaces both. `shortcuts` may be null. */
inline bool isDeleteTrackKey(const ShortcutManager* shortcuts, const juce::KeyPress& key) {
    const auto binding =
        shortcuts != nullptr ? shortcuts->getBinding("timelineDeleteFocusedTrack") : defaultDeleteTrackKey();
    if (ShortcutManager::keyPressMatches(binding, key))
        return true;
    return binding == defaultDeleteTrackKey() && key == juce::KeyPress(juce::KeyPress::deleteKey);
}

} // namespace synth::ui
