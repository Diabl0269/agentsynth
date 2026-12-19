#pragma once

#include "ChordSymbolStyle.h"
#include "Modules/Sequencer/SequencerChords.h"
#include "Modules/Sequencer/SequencerPattern.h"
#include "Music/MusicalScale.h"
#include <juce_core/juce_core.h>
#include <vector>

// The Poly Sequencer's chord naming and the chord picker's contents, pure so they are unit-tested directly. A chord
// is stored as a type; its notes come from the step's played pitch.
// docs/modules/sequencer-design.md#poly-sequencer-chords.
namespace synth::ui::stepgrid {

struct ChordChip {
    SequencerChord chord = SequencerChord::Unison;
    juce::String name;
};

struct ChordRow {
    juce::String label;
    std::vector<ChordChip> chips;
};

/** What the picker shows for a step whose played pitch is `rootPitch`: the in-key rows, then the rows outside the key.
 *  `firstOutsideRow` is the index of the first row under "Outside the key". */
struct ChordPickerContent {
    juce::String header;
    std::vector<ChordRow> rows;
    int firstOutsideRow = 0;
};

ChordPickerContent chordPickerContent(int rootPitch, const MusicalScale& scale);

/** The name of `chord` in `style`, by default the style in force (chordName for Standard). Unknown shapes keep their
 *  interval list. */
juce::String styledChordName(const ScaleChord& chord, ChordSymbolStyle style = chordSymbolStyle());

/** A step's label over its bar: the chord's name; with a scale also its roman numeral and the scale's name, which the
 *  card does not draw (tooltip and screen reader only, see `spoken`). A single note is just the note
 *  name (octave numbering where middle C is C3). `shorter` holds the name's shorter forms, longest first, ending at
 *  the root's pitch class: G#m7b5 shortens to G# half-diminished 7 (the o-slash symbol), then G# o-slash, then "G#". */
struct ChordLabel {
    juce::String name;
    juce::String numeral;
    std::vector<juce::String> shorter;
    juce::String scaleName; ///< "C major": the key the numeral counts from, empty with no numeral.
    juce::String text() const { return numeral.isEmpty() ? name : name + " " + numeral; }
    /** The full name with what the numeral means, for the tooltip and the screen reader: "Dm7, chord ii7 of C major".
     */
    juce::String spoken() const { return numeral.isEmpty() ? name : name + ", chord " + numeral + " of " + scaleName; }
    bool operator==(const ChordLabel&) const = default;
};

/** The longest form of `label`'s name that fits a label `maxWidth` px wide (11 px text): the name itself, else its
 *  short symbol, its triad, its compact mark, and at last its root, which is shown whole even when wider; never an
 *  ellipsis. */
juce::String shortChordName(const ChordLabel& label, float maxWidth);

/** The widest root a name can shorten to ("G#"), in the 11 px label font: the room a label needs at least. */
float widestRootWidth();

/** The label of a single note `pitch`: "G#3", shortening to "G#". */
ChordLabel noteLabel(int pitch);

/** A step's label, spelled in `style` (by default the style in force; the style cross-fade asks for the old one). */
ChordLabel chordLabelFor(SequencerChord chord, int playedRoot, const MusicalScale& scale, std::uint32_t seed,
                         int stepIndex, ChordSymbolStyle style = chordSymbolStyle());

} // namespace synth::ui::stepgrid
