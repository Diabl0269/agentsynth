#pragma once

// A repair of a local model's bass part in a "song", before expandSong reads it. A small model writes a bass
// Oscillator two octaves down on notes that are already low, so the part sounds below the range of a laptop speaker
// (a fundamental of 14 Hz): it is in the render and cannot be heard. App-only, like SongBarRepair: a hosted answer
// reaches the app already expanded and has its own repairs on the server.

#include <juce_core/juce_core.h>

namespace synth::projectgenerate {

/** `envelope` with every bass Oscillator track of its "song" lifted by whole octaves until its lowest note sounds at
 * or above E1 (41 Hz). A bass track is an `addInstrumentTrack` op whose name contains "bass" and whose instrument is
 * an Oscillator with an `octave` below 0; its notes are the song patterns written for that track name. Returns
 * `envelope` itself, uncopied, when nothing needs repair; otherwise adds one line per lifted track to `notes`. */
juce::var repairSongBass(const juce::var& envelope, juce::StringArray& notes);

} // namespace synth::projectgenerate
