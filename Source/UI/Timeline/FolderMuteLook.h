#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

// FolderMuteLook (docs/timeline/track-folders.md#audio): how a track silenced only by its folder reads. The track
// header's M and the mixer strip's M both use it, so the same state looks and explains itself the same way in both:
// the M is lit but dimmer than a mute of the track's own, and its tooltip names the folder.
namespace synth::ui {

/** The M button's fill for a track muted only by its folder, from the fill of a mute of its own. */
inline juce::Colour mutedByFolderColour(juce::Colour muteOn) { return muteOn.withAlpha(0.4f); }

/** The M button's tooltip for a track muted only by its folder `folderName`. */
inline juce::String mutedByFolderTooltip(const juce::String& folderName) {
    return "Muted by the folder " + folderName + ". Press to mute this track on its own too.";
}

/** The property a button carries while it shows the by-folder look, so a theme change keeps the dimmer fill. */
inline const char* mutedByFolderProperty() { return "mutedByFolder"; }

} // namespace synth::ui
