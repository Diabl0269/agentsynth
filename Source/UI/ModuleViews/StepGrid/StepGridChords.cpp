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

// How each style writes one chord quality (chordQualities in MusicalScale.h, keyed by its Standard suffix): the full
// suffix, then the rungs a narrow column steps down through (the short symbol, the triad mark and the compact mark,
// each empty when that rung adds nothing). Every style keeps its own spelling on every rung (Spelled out F#min7 >
// F#min, Compact DM7 > D); a half-diminished chord, which has no shorter spelled-out form, steps through the o-slash in
// every style, and a minor chord always ends on the lead-sheet minus (F#-) before the bare root, so a narrow column
// never shows a minor chord as a major one. A quality with no row (major, 7, sus2, add9, 6) reads the same in every
// style.
struct StyleRow {
    const char* suffix; // the quality's Standard suffix
    juce::String name;
    juce::String shortSymbol;
    juce::String triad;
    juce::String compact;
};

const juce::String& halfDimMark() {
    static const juce::String mark = juce::String::fromUTF8("\xC3\xB8"); // o-slash, half-diminished
    return mark;
}
const juce::String& dimMark() {
    static const juce::String mark = juce::String::fromUTF8("\xC2\xB0"); // degree sign, diminished
    return mark;
}

// Standard: the suffix as chordQualities spells it (Cmaj7, Cm7, Cm7b5), stepping down through the chart marks.
const std::vector<StyleRow>& standardRows() {
    static const std::vector<StyleRow> table = {
        {"m7b5", "m7b5", halfDimMark() + "7", halfDimMark(), ""},
        {"dim7", "dim7", dimMark() + "7", dimMark(), ""},
        {"mMaj7", "mMaj7", "mM7", "m", "-"},
        {"maj7#5", "maj7#5", "+M7", "+", ""},
        {"maj7", "maj7", "M7", "", ""},
        {"dim", "dim", dimMark(), dimMark(), ""},
        {"aug", "aug", "+", "+", ""},
        {"sus4", "sus4", "sus", "", ""},
        {"m7", "m7", "", "m", "-"},
        {"madd9", "madd9", "", "m", "-"},
        {"m6", "m6", "", "m", "-"},
        {"m", "m", "", "m", "-"},
    };
    return table;
}

// Spelled out: min for minor, like Cubase's default chord text (Cmin7, Cmin7b5); dim and aug step down to their marks.
const std::vector<StyleRow>& spelledOutRows() {
    static const std::vector<StyleRow> table = {
        {"m7b5", "min7b5", halfDimMark() + "7", halfDimMark(), ""},
        {"dim7", "dim7", dimMark() + "7", dimMark(), ""},
        {"mMaj7", "minMaj7", "", "min", "-"},
        {"maj7#5", "maj7#5", "", "aug", "+"},
        {"maj7", "maj7", "", "", ""},
        {"dim", "dim", "", "", dimMark()},
        {"aug", "aug", "", "", "+"},
        {"sus4", "sus4", "sus", "", ""},
        {"m7", "min7", "", "min", "-"},
        {"madd9", "minadd9", "", "min", "-"},
        {"m6", "min6", "", "min", "-"},
        {"m", "min", "", "", "-"},
    };
    return table;
}

// Compact: the chart and songbook marks (CM7, Cm7, C o-slash 7, C degree, C+).
const std::vector<StyleRow>& compactRows() {
    static const std::vector<StyleRow> table = {
        {"m7b5", halfDimMark() + "7", "", halfDimMark(), ""},
        {"dim7", dimMark() + "7", "", dimMark(), ""},
        {"mMaj7", "mM7", "", "m", "-"},
        {"maj7#5", "+M7", "", "+", ""},
        {"maj7", "M7", "", "", ""},
        {"dim", dimMark(), "", "", ""},
        {"aug", "+", "", "", ""},
        {"sus4", "sus4", "sus", "", ""},
        {"m7", "m7", "", "m", "-"},
        {"madd9", "madd9", "", "m", "-"},
        {"m6", "m6", "", "m", "-"},
        {"m", "m", "", "", "-"},
    };
    return table;
}

// Lead sheet: the jazz marks (C delta 7, C-7, C o-slash 7, C degree, C+); a minor chord's triad is already the minus.
const std::vector<StyleRow>& leadSheetRows() {
    static const juce::String delta = juce::String::fromUTF8("\xCE\x94"); // Greek capital delta, major seventh
    static const std::vector<StyleRow> table = {
        {"m7b5", halfDimMark() + "7", "", halfDimMark(), ""},
        {"dim7", dimMark() + "7", "", dimMark(), ""},
        {"mMaj7", "-" + delta + "7", "", "-", ""},
        {"maj7#5", delta + "7#5", "", "+", ""},
        {"maj7", delta + "7", "", "", ""},
        {"dim", dimMark(), "", dimMark(), ""},
        {"aug", "+", "", "+", ""},
        {"sus4", "sus4", "sus", "", ""},
        {"m7", "-7", "", "-", ""},
        {"madd9", "-add9", "", "-", ""},
        {"m6", "-6", "", "-", ""},
        {"m", "-", "", "-", ""},
    };
    return table;
}

const std::vector<StyleRow>& rowsOf(ChordSymbolStyle style) {
    switch (style) {
    case ChordSymbolStyle::spelledOut:
        return spelledOutRows();
    case ChordSymbolStyle::compact:
        return compactRows();
    case ChordSymbolStyle::leadSheet:
        return leadSheetRows();
    case ChordSymbolStyle::standard:
        break;
    }
    return standardRows();
}

const StyleRow* styleRowFor(const ScaleChord& chord, ChordSymbolStyle style) {
    const auto* quality = synth::detail::findChordQuality(synth::detail::chordIntervals(chord));
    if (quality == nullptr)
        return nullptr;
    for (const auto& row : rowsOf(style))
        if (juce::String(quality->nameSuffix) == row.suffix)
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

// "major": the scale's own name, or a preset's when only its mask is known (a card's key carries no name), else
// "scale".
juce::String scaleWord(const MusicalScale& scale) {
    if (scale.name.isNotEmpty())
        return scale.name.toLowerCase();
    for (const auto& preset : builtInScalePresets())
        if (preset.mask == (scale.mask & 0xFFF))
            return juce::String(preset.name).toLowerCase();
    return "scale";
}

ChordLabel builtChordLabel(const ScaleChord& built, const MusicalScale& scale, ChordSymbolStyle style) {
    ChordLabel label;
    label.name = styledChordName(built, style);
    if (!scale.isChromatic() && scale.mask != 0) {
        label.numeral = romanNumeral(scale, built);
        label.scaleName = pitchClassName(scale.rootPitchClass) + " " + scaleWord(scale);
    }
    const juce::String root = pitchClassName(built.rootPitch);
    juce::String shortSymbol, triad, compact;
    if (const auto* row = styleRowFor(built, style)) {
        const auto rung = [&](const juce::String& mark) { return mark.isEmpty() ? juce::String() : root + mark; };
        shortSymbol = rung(row->shortSymbol);
        triad = rung(row->triad);
        compact = rung(row->compact);
    }
    label.shorter = ladderBelow(label.name, root, {shortSymbol, triad, compact});
    return label;
}

} // namespace

ChordSymbolStyle chordSymbolStyle() { return styleValue(); }

void setChordSymbolStyle(ChordSymbolStyle style) { styleValue() = style; }

juce::String chordSymbolStyleToString(ChordSymbolStyle style) {
    switch (style) {
    case ChordSymbolStyle::spelledOut:
        return "spelledOut";
    case ChordSymbolStyle::compact:
        return "compact";
    case ChordSymbolStyle::leadSheet:
        return "leadSheet";
    case ChordSymbolStyle::standard:
        break;
    }
    return "standard";
}

ChordSymbolStyle chordSymbolStyleFromString(const juce::String& text) {
    for (const auto style : kChordSymbolStyles)
        if (text == chordSymbolStyleToString(style))
            return style;
    return ChordSymbolStyle::standard;
}

juce::String chordSymbolStyleMenuName(ChordSymbolStyle style) {
    switch (style) {
    case ChordSymbolStyle::spelledOut:
        return "Spelled out (Cmaj7, Cmin7, Cmin7b5)";
    case ChordSymbolStyle::compact:
        return juce::String::fromUTF8("Compact (CM7, Cm7, C\xC3\xB8"
                                      "7)");
    case ChordSymbolStyle::leadSheet:
        return juce::String::fromUTF8("Lead sheet (C\xCE\x94"
                                      "7, C-7, C\xC3\xB8"
                                      "7)");
    case ChordSymbolStyle::standard:
        break;
    }
    return "Standard (Cmaj7, Cm7, Cm7b5)";
}

juce::String chordSymbolStyleShortName(ChordSymbolStyle style) {
    return chordSymbolStyleMenuName(style).upToFirstOccurrenceOf(" (", false, false);
}

juce::String chordSymbolStyleHint() {
    return "Chord symbols: " + chordSymbolStyleShortName(chordSymbolStyle()) + " (change in Preferences or Cmd+K)";
}

juce::String styledChordName(const ScaleChord& chord, ChordSymbolStyle style) {
    if (style == ChordSymbolStyle::standard)
        return chordName(chord);
    if (const auto* row = styleRowFor(chord, style))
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
                         int stepIndex, ChordSymbolStyle style) {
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
    return builtChordLabel(scaleChordOf(chord, playedRoot, scale, seed, stepIndex), scale, style);
}

ChordPickerContent chordPickerContent(int rootPitch, const MusicalScale& scale) {
    ChordPickerContent content;
    const juce::String rootName = pitchClassName(rootPitch);
    const bool hasScale = !scale.isChromatic() && scale.mask != 0;
    content.header = hasScale ? "Chords that fit " + pitchClassName(scale.rootPitchClass) + " " + scaleWord(scale) +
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
