#pragma once

#include <juce_core/juce_core.h>

// How the Poly Sequencer writes chord symbols (Preferences > Chord symbols, a Cmd+K row too). Kept apart from
// StepGridChords.h so the Preferences tab header and the palette reach it without the chord model.
namespace synth::ui::stepgrid {

/** How chord symbols are written (Preferences > Chord symbols). Standard spells the quality out (Cmaj7, Cm7, Cm7b5,
 *  Cdim); Lead sheet uses the jazz marks (a delta for maj7, a minus for minor, an o-slash for half-diminished, a degree
 * sign). Process-wide, like the Animations mode: the Preferences row and the palette row set it, MainComponent applies
 * the saved value at launch. */
enum class ChordSymbolStyle { standard, leadSheet };

constexpr const char* kChordSymbolStyleKey = "chordSymbolStyle";
ChordSymbolStyle chordSymbolStyle();
void setChordSymbolStyle(ChordSymbolStyle style);
/** "standard" or "leadSheet"; an unknown string reads as standard. */
juce::String chordSymbolStyleToString(ChordSymbolStyle style);
ChordSymbolStyle chordSymbolStyleFromString(const juce::String& text);

} // namespace synth::ui::stepgrid
