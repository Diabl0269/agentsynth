#include "StepGridChords.h"
#include "Music/NoteNames.h"
#include "StepGridModel.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <algorithm>

namespace synth::ui::stepgrid {

namespace {

ChordSymbolStyle& styleValue() {
    static ChordSymbolStyle style = ChordSymbolStyle::standard;
    return style;
}

ScaleChord scaleChordOf(SequencerChord chord, int root, const MusicalScale& scale, std::uint32_t seed, int stepIndex) {
    const auto notes = sequencerChordNotes(chord, root, scale, seed, stepIndex);
    ScaleChord out;
    out.rootPitch = root;
    for (int i = 0; i < notes.count && out.count < (int)out.notes.size(); ++i)
        out.notes[(size_t)out.count++] = notes.notes[(size_t)i];
    return out;
}

std::vector<int> sortedNotes(const ScaleChord& chord) {
    std::vector<int> notes(chord.notes.begin(), chord.notes.begin() + chord.count);
    std::sort(notes.begin(), notes.end());
    return notes;
}

juce::String pitchClassName(int pitch) { return noteNameWithOctave(pitch).trimCharactersAtEnd("0123456789-"); }

// The chord types that are not a plain stack of named intervals: the label spells them with the note and the type.
bool isPlainNote(SequencerChord chord) {
    return chord == SequencerChord::Unison || chord == SequencerChord::Fifths || chord == SequencerChord::Octaves ||
           chord == SequencerChord::Random;
}

// The lead-sheet ladder of a chord quality's name suffix (chordQualities in MusicalScale.h): the short symbol and the
// triad suffix and the compact quality mark, each empty when that rung adds nothing (Bmadd9 has no shorter standard
// symbol and goes to Bm; a major chord's triad is its root alone). A minor chord ends on the lead-sheet minus (F#-)
// before the bare root, so a narrow column never shows a minor chord as a major one; dim, half-dim and aug already
// keep their own mark in the triad rung.
struct SuffixLadder {
    const char* suffix;
    juce::String shortSymbol;
    juce::String triad;
    juce::String compact; // the lead-sheet mark that keeps the quality when no suffix fits: "-" for a minor chord
};

const std::vector<SuffixLadder>& suffixLadders() {
    static const juce::String halfDim = juce::String::fromUTF8("\xC3\xB8"); // o-slash, half-diminished
    static const juce::String dim = juce::String::fromUTF8("\xC2\xB0");     // degree sign, diminished
    static const std::vector<SuffixLadder> table = {
        {"m7b5", halfDim + "7", halfDim},
        {"dim7", dim + "7", dim},
        {"mMaj7", "mM7", "m", "-"},
        {"maj7#5", "+M7", "+"},
        {"maj7", "M7", ""},
        {"dim", dim, dim},
        {"aug", "+", "+"},
        {"sus4", "sus", ""},
        {"m7", "", "m", "-"},
        {"madd9", "", "m", "-"},
        {"m6", "", "m", "-"},
        {"m", "", "m", "-"},
    };
    return table;
}

// The lead-sheet style of one quality: the full suffix, then the rungs below it (the short symbol, the triad mark and
// the compact mark, each empty when that rung adds nothing). A minor chord ends on the minus, never on a bare root.
struct LeadSheetRow {
    const char* suffix; // the quality's Standard suffix (chordQualities in MusicalScale.h)
    juce::String name;
    juce::String shortSymbol;
    juce::String triad;
};

const std::vector<LeadSheetRow>& leadSheetRows() {
    static const juce::String halfDim = juce::String::fromUTF8("\xC3\xB8"); // o-slash
    static const juce::String dim = juce::String::fromUTF8("\xC2\xB0");     // degree sign
    static const juce::String delta = juce::String::fromUTF8("\xCE\x94");   // Greek capital delta, major seventh
    static const std::vector<LeadSheetRow> table = {
        {"m7b5", halfDim + "7", "", halfDim},
        {"dim7", dim + "7", "", dim},
        {"mMaj7", "-" + delta + "7", "", "-"},
        {"maj7#5", delta + "7#5", "", "+"},
        {"maj7", delta + "7", "", ""},
        {"dim", dim, "", dim},
        {"aug", "+", "", "+"},
        {"sus4", "sus4", "sus", ""},
        {"m7", "-7", "", "-"},
        {"madd9", "-add9", "", "-"},
        {"m6", "-6", "", "-"},
        {"m", "-", "", "-"},
    };
    return table;
}

const LeadSheetRow* leadSheetRowFor(const char* suffix) {
    for (const auto& row : leadSheetRows())
        if (juce::String(suffix) == row.suffix)
            return &row;
    return nullptr;
}

// The rungs below `name`, longest first and each different from the one before, ending at `root`.
std::vector<juce::String> ladderBelow(const juce::String& name, const juce::String& root,
                                      std::initializer_list<juce::String> between) {
    std::vector<juce::String> rungs;
    juce::String last = name;
    for (const auto& rung : between)
        if (rung.isNotEmpty() && rung != last && rung != root)
            rungs.push_back(last = rung);
    if (root != name)
        rungs.push_back(root);
    return rungs;
}

ChordLabel builtChordLabel(const ScaleChord& built, const MusicalScale& scale) {
    ChordLabel label;
    label.name = styledChordName(built);
    if (!scale.isChromatic() && scale.mask != 0)
        label.numeral = romanNumeral(scale, built);
    const juce::String root = pitchClassName(built.rootPitch);
    const auto* quality = synth::detail::findChordQuality(synth::detail::chordIntervals(built));
    juce::String shortSymbol, triad, compact;
    if (quality != nullptr && chordSymbolStyle() == ChordSymbolStyle::leadSheet) {
        if (const auto* row = leadSheetRowFor(quality->nameSuffix)) {
            shortSymbol = row->shortSymbol.isEmpty() ? juce::String() : root + row->shortSymbol;
            triad = row->triad.isEmpty() ? juce::String() : root + row->triad;
        }
    } else if (quality != nullptr)
        for (const auto& rung : suffixLadders())
            if (juce::String(quality->nameSuffix) == rung.suffix) {
                shortSymbol = rung.shortSymbol.isEmpty() ? juce::String() : root + rung.shortSymbol;
                triad = rung.triad.isEmpty() ? juce::String() : root + rung.triad;
                compact = rung.compact.isEmpty() ? juce::String() : root + rung.compact;
            }
    label.shorter = ladderBelow(label.name, root, {shortSymbol, triad, compact});
    return label;
}

} // namespace

ChordSymbolStyle chordSymbolStyle() { return styleValue(); }

void setChordSymbolStyle(ChordSymbolStyle style) { styleValue() = style; }

juce::String chordSymbolStyleToString(ChordSymbolStyle style) {
    return style == ChordSymbolStyle::leadSheet ? "leadSheet" : "standard";
}

ChordSymbolStyle chordSymbolStyleFromString(const juce::String& text) {
    return text == "leadSheet" ? ChordSymbolStyle::leadSheet : ChordSymbolStyle::standard;
}

juce::String styledChordName(const ScaleChord& chord) {
    if (chordSymbolStyle() == ChordSymbolStyle::standard)
        return chordName(chord);
    if (const auto* quality = synth::detail::findChordQuality(synth::detail::chordIntervals(chord)))
        if (const auto* row = leadSheetRowFor(quality->nameSuffix))
            return juce::String(synth::detail::sharpNoteName(chord.rootPitch)) + row->name;
    return chordName(chord);
}

juce::String shortChordName(const ChordLabel& label, float maxWidth) {
    using synth::theme::AppLookAndFeel;
    constexpr float kFont = 11.0f;
    if (label.shorter.empty() || (float)AppLookAndFeel::uiTextWidth(label.name, kFont) <= maxWidth)
        return label.name;
    for (const auto& rung : label.shorter)
        if ((float)AppLookAndFeel::uiTextWidth(rung, kFont) <= maxWidth)
            return rung;
    return label.shorter.back();
}

float widestRootWidth() {
    float widest = 0.0f;
    for (int pitchClass = 0; pitchClass < 12; ++pitchClass)
        widest = std::max(widest, (float)synth::theme::AppLookAndFeel::uiTextWidth(pitchClassName(pitchClass), 11.0f));
    return widest;
}

ChordLabel noteLabel(int pitch) {
    ChordLabel label{noteName(pitch), {}, {}};
    label.shorter = ladderBelow(label.name, pitchClassName(pitch), {});
    return label;
}

ChordLabel chordLabelFor(SequencerChord chord, int playedRoot, const MusicalScale& scale, std::uint32_t seed,
                         int stepIndex) {
    if (chord == SequencerChord::Unison)
        return noteLabel(playedRoot);
    if (isPlainNote(chord)) {
        // "G#3 5ths": the octave goes first, then the kind. The power-chord symbol "G#5" is not a rung: beside the
        // grid's octave-numbered note names it reads as the note G#5.
        const juce::String root = pitchClassName(playedRoot);
        ChordLabel label{noteName(playedRoot) + " " + chordId(chord), {}, {}};
        label.shorter = ladderBelow(label.name, root, {root + " " + chordId(chord)});
        return label;
    }
    return builtChordLabel(scaleChordOf(chord, playedRoot, scale, seed, stepIndex), scale);
}

ChordPickerContent chordPickerContent(int rootPitch, const MusicalScale& scale) {
    ChordPickerContent content;
    const juce::String rootName = pitchClassName(rootPitch);
    const bool hasScale = !scale.isChromatic() && scale.mask != 0;
    content.header = hasScale ? "Chords that fit " + pitchClassName(scale.rootPitchClass) + " " +
                                    (scale.name.isNotEmpty() ? scale.name.toLowerCase() : juce::String("scale")) +
                                    " on " + rootName
                              : "Chords on " + rootName;

    const auto inKey = [&](SequencerChord chord) {
        return ChordChip{chord, styledChordName(scaleChordOf(chord, rootPitch, scale, 0, 0))};
    };
    content.rows.push_back({"Triad", {inKey(SequencerChord::ScaleTriad)}});
    content.rows.push_back({"Seventh", {inKey(SequencerChord::ScaleSeventh)}});
    content.rows.push_back({"Sus", {inKey(SequencerChord::ScaleSus2), inKey(SequencerChord::ScaleSus4)}});
    content.rows.push_back({"Add", {inKey(SequencerChord::ScaleAdd9), inKey(SequencerChord::ScaleSixth)}});
    content.firstOutsideRow = (int)content.rows.size();

    std::vector<std::vector<int>> inKeyNotes;
    for (const auto& row : content.rows)
        for (const auto& chip : row.chips)
            inKeyNotes.push_back(sortedNotes(scaleChordOf(chip.chord, rootPitch, scale, 0, 0)));

    ChordRow borrowed{"Borrowed", {}};
    for (const auto chord : {SequencerChord::Major, SequencerChord::Minor, SequencerChord::Dom7, SequencerChord::Min7,
                             SequencerChord::Maj7, SequencerChord::Dim, SequencerChord::Aug, SequencerChord::Sus2,
                             SequencerChord::Sus4, SequencerChord::Sixth, SequencerChord::Min6, SequencerChord::Add9,
                             SequencerChord::Dim7, SequencerChord::HalfDim7, SequencerChord::MinMaj7}) {
        const auto built = scaleChordOf(chord, rootPitch, scale, 0, 0);
        if (std::find(inKeyNotes.begin(), inKeyNotes.end(), sortedNotes(built)) != inKeyNotes.end())
            continue;
        borrowed.chips.push_back({chord, styledChordName(built)});
    }
    content.rows.push_back(std::move(borrowed));

    ChordRow more{"More", {}};
    for (const auto chord :
         {SequencerChord::Unison, SequencerChord::Fifths, SequencerChord::Octaves, SequencerChord::Random})
        more.chips.push_back({chord, chordId(chord)});
    content.rows.push_back(std::move(more));
    return content;
}

} // namespace synth::ui::stepgrid
