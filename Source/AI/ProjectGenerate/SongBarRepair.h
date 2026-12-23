#pragma once

// A repair of a "song" before expandSong reads it, for a small local model's habit: a pattern declares 4 bars,
// writes notes in the first one or two and goes silent for the rest. App-only: hosted answers reach the app
// already expanded, so this is deliberately not part of the port in SongLayout.

#include <juce_core/juce_core.h>

namespace synth::projectgenerate {

/** `envelope` with every song pattern that stops early repeating its written bars up to its "bars" count (a pitched
 * part, one the answer builds on an instrument other than a Drum Kit or Sampler with two or more different pitches,
 * repeats them rearranged: the pitches shift along the written order in each repeat and the last repeat plays them
 * reversed, so the line stays in key; any other part repeats unchanged), and with notes written past that count left
 * out (expandSong would skip the whole pattern, a silent track). A silent gap between written bars is kept, as is a
 * pattern of a single note (one hit, one impact). A pattern whose notes do not parse is left for expandSong to report.
 * Returns `envelope` itself, uncopied, when nothing needs repair; otherwise adds a line per kind of repair to `notes`.
 * A track none of whose patterns any section plays gets its first pattern added to the sections that play the most
 * patterns, so no built part stays silent. */
juce::var repairSongBars(const juce::var& envelope, juce::StringArray& notes);

} // namespace synth::projectgenerate
