#pragma once

#include <juce_core/juce_core.h>

// How the Poly Sequencer writes chord symbols (Preferences > Chord symbols, a Cmd+K row too). Kept apart from
// StepGridChords.h so the Preferences tab header and the palette reach it without the chord model.
namespace synth::ui::stepgrid {

/** How chord symbols are written (Preferences > Chord symbols). Standard writes the short suffixes (Cmaj7, Cm7,
 *  Cm7b5, Cdim); Spelled out writes min for minor (Cmaj7, Cmin7, Cmin7b5); Compact uses the chart marks (CM7, Cm7, C
 *  o-slash 7, C degree, C+); Lead sheet uses the jazz marks (a delta for maj7, a minus for minor, an o-slash for
 * half-diminished, a degree sign). Process-wide, like the Animations mode: the Preferences row and the palette row set
 * it, MainComponent applies the saved value at launch. New styles go at the end: the saved value is the name, not the
 * number. */
enum class ChordSymbolStyle { standard, leadSheet, spelledOut, compact };

/** Every style in the order the Preferences menu and the Cmd+K row list them. */
inline constexpr ChordSymbolStyle kChordSymbolStyles[] = {ChordSymbolStyle::standard, ChordSymbolStyle::spelledOut,
                                                          ChordSymbolStyle::compact, ChordSymbolStyle::leadSheet};

constexpr const char* kChordSymbolStyleKey = "chordSymbolStyle";
ChordSymbolStyle chordSymbolStyle();
void setChordSymbolStyle(ChordSymbolStyle style);
/** "standard", "spelledOut", "compact" or "leadSheet"; an unknown string reads as standard. */
juce::String chordSymbolStyleToString(ChordSymbolStyle style);
ChordSymbolStyle chordSymbolStyleFromString(const juce::String& text);
/** The menu item for `style`, with three examples: "Compact (CM7, Cm7, C o-slash 7)". */
juce::String chordSymbolStyleMenuName(ChordSymbolStyle style);
/** The style's name without its examples: "Standard", "Spelled out", "Compact", "Lead sheet". */
juce::String chordSymbolStyleShortName(ChordSymbolStyle style);
/** The tooltip line that names the style in force and where to change it: "Chord symbols: Standard (change in
 *  Preferences or Cmd+K)". The one place a card tells you the Lead sheet style (the minor chord's minus) exists. */
juce::String chordSymbolStyleHint();

} // namespace synth::ui::stepgrid
