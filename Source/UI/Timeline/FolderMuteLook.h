#pragma once

#include "UI/Layout/ButtonStateEase.h"
#include <juce_gui_basics/juce_gui_basics.h>

// FolderMuteLook (docs/timeline/track-folders.md#audio): how a track's M reads. The track header's M and the mixer
// strip's M both show it through showMuteState, so the same state looks and explains itself the same way in both: lit
// for the track's own mute, ringed (lit edge, empty middle) while its folder mutes it, and a tooltip naming the folder.
// Each change eases (ButtonStateEase).
namespace synth::ui {

/** The M button's tooltip for a track muted only by its folder `folderName`. */
inline juce::String mutedByFolderTooltip(const juce::String& folderName) {
    return "Muted by the folder " + folderName + ". Press to mute this track on its own too.";
}

/** Shows a mute on `m`: lit when `ownMute`, ringed while `mutingFolder` (the folder's name, empty when no folder mutes
 *  it) holds it. Returns true when only the folder mutes it, the case the tooltip and screen-reader name explain. */
inline bool showMuteState(juce::Button& m, bool ownMute, const juce::String& mutingFolder) {
    const bool ringed = mutingFolder.isNotEmpty();
    m.setToggleState(ownMute, juce::dontSendNotification);
    if ((bool)m.getProperties()[ButtonStateEase::kRingProperty] != ringed) {
        m.getProperties().set(ButtonStateEase::kRingProperty, ringed);
        m.repaint();
    }
    return ringed && !ownMute;
}

} // namespace synth::ui
