#pragma once

#include "Music/SongKey.h"
#include <juce_gui_basics/juce_gui_basics.h>

// VoiceInputWords.h (docs/timeline/tracks.md#voice-in): the words of a MIDI track's Voice in row in the routing pane --
// headings, tooltips, descriptions and the song-key suggestion -- in one place so the row, the tests and the docs say
// the same thing. A tooltip explains; it never repeats the control's own label.
namespace synth::ui::voice_words {

inline juce::String inputHeading() { return "Voice in"; }
inline juce::String notesHeading() { return "Notes"; }
inline juce::String exactPitch() { return "Exact pitch"; }
inline juce::String snapToKey() { return "Snap to key"; }

inline juce::String inputTitle(const juce::String& value) { return "Voice in, " + value; }
inline juce::String inputDescription() {
    return "The input whose pitch this track's instrument follows. Opens a menu to choose one, or none.";
}
inline juce::String inputTooltip(bool warning, const juce::String& note) {
    return warning ? "Where this track listens for a voice. " + note
                   : juce::String("Where this track listens for a voice. Click to choose an input.");
}

inline juce::String notesDescription() {
    return "Whether the instrument plays the exact pitch you sing or snaps the notes to the song key. Left and Right "
           "change it.";
}
inline juce::String notesTooltip() {
    return "Exact pitch plays the pitch you sing, unchanged. Snap to key moves each note to the nearest note of the "
           "song key.";
}

inline juce::String noKeyCaption() { return "No song key - playing exact pitch"; }
inline juce::String noKeyTooltip() {
    return "Snap to key needs a song key, so the notes play at the exact pitch until it has one.";
}
inline juce::String useKeyText(const synth::MusicalScale& key) { return "Use " + synth::keyDisplayName(key); }
inline juce::String useKeyTooltip(const synth::MusicalScale& key) {
    return "Sets the song key to " + synth::keyDisplayName(key) +
           ", the key your humming fits best. Undo puts it back.";
}
inline juce::String useKeyDescription() { return "Sets the song key to the key your humming fits best."; }

} // namespace synth::ui::voice_words
