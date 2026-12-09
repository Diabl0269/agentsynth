// StepGridChordLabelFitTests.cpp -- a Poly Sequencer chord name in a narrow column: it shortens along the lead-sheet
// ladder (full name, short symbol, triad, root) and never to an ellipsis, and its hover pill stands clear of the
// column's focus ring at every column width and on every theme.
#include "Music/MusicalScale.h"
#include "StepGridCardFixture.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/StepGrid/StepGridChords.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/Theme.h"
#include <iostream>

std::vector<synth::theme::Theme> stepGridTestThemes(); // StepGridWrittenOutlineTests.cpp

using stepgrid_test::SeqCard;
using synth::SequencerChord;
using synth::theme::AppLookAndFeel;
using synth::ui::stepgrid::ChordLabel;
using synth::ui::stepgrid::chordLabelFor;
using synth::ui::stepgrid::ChordSymbolStyle;
using synth::ui::stepgrid::shortChordName;

namespace {

const juce::String kHalfDim = juce::String::fromUTF8("\xC3\xB8");
const juce::String kDim = juce::String::fromUTF8("\xC2\xB0");

// The compact rung that keeps a chord's quality (root + minus, o-slash, degree or plus), or empty for a major-family
// chord, whose bare root is correct. Read off the name's suffix after the root (the label's last rung).
juce::String compactQualityRung(const ChordLabel& label) {
    if (label.shorter.empty())
        return {};
    const auto root = label.shorter.back();
    if (!label.name.startsWith(root))
        return {};
    const auto suffix = label.name.substring(root.length());
    if (suffix == "m7b5")
        return root + kHalfDim;
    if (suffix == "dim7" || suffix == "dim")
        return root + kDim;
    if (suffix == "maj7#5" || suffix == "aug")
        return root + "+";
    if (suffix == "mMaj7" || suffix == "m7" || suffix == "madd9" || suffix == "m6" || suffix == "m")
        return root + "-";
    return {};
}

// The style is process-wide: put it back after every test here.
struct StyleGuard {
    explicit StyleGuard(ChordSymbolStyle style) { synth::ui::stepgrid::setChordSymbolStyle(style); }
    ~StyleGuard() { synth::ui::stepgrid::setChordSymbolStyle(ChordSymbolStyle::standard); }
};

const juce::String kDelta = juce::String::fromUTF8("\xCE\x94");

float textWidth(const juce::String& text) { return (float)AppLookAndFeel::uiTextWidth(text, 11.0f); }

ChordLabel labelOn(SequencerChord chord, int root, const synth::MusicalScale& scale = {}) {
    return chordLabelFor(chord, root, scale, 7u, 3);
}

// The name of `label` as each width from roomy to nothing shows it, without repeats.
std::vector<juce::String> shownAsItNarrows(const ChordLabel& label) {
    std::vector<juce::String> shown;
    for (float width = 80.0f; width >= 0.0f; width -= 0.5f) {
        const auto name = shortChordName(label, width);
        if (shown.empty() || shown.back() != name)
            shown.push_back(name);
    }
    return shown;
}

std::vector<ChordLabel> everyChordLabel() {
    const synth::MusicalScale chromatic;
    const auto cMajor = synth::makeScale(0, 0);
    const auto aHarmonicMinor = synth::makeScale(9, 2); // its III is Cmaj7#5
    std::vector<ChordLabel> labels;
    for (const auto style : {ChordSymbolStyle::standard, ChordSymbolStyle::leadSheet}) {
        StyleGuard guard(style);
        for (int chord = 0; chord < synth::kSequencerChordCount; ++chord)
            for (int root = 36; root < 84; ++root)
                for (const auto* scale : {&chromatic, &cMajor, &aHarmonicMinor})
                    labels.push_back(chordLabelFor((SequencerChord)chord, root, *scale, 7u, 3));
    }
    return labels;
}

// The Poly Sequencer's 16 viewed steps at three spreads of pitch, so labels sit above their bars, below them at the
// top row, and in the narrowest and widest pitch ranges.
std::vector<std::vector<int>> pitchSpreads() {
    std::vector<int> same(16, 60), wide(16), extremes(16);
    for (int s = 0; s < 16; ++s) {
        wide[(size_t)s] = 36 + s * 36 / 15;
        extremes[(size_t)s] = s % 2 == 0 ? 40 : 76;
    }
    return {same, wide, extremes};
}

void setPitches(SeqCard& c, const std::vector<int>& pitches) {
    auto pattern = c.module->getPattern();
    for (size_t s = 0; s < pitches.size(); ++s) {
        pattern.steps[s].pitch = (std::uint8_t)pitches[s];
        pattern.steps[s].chord = SequencerChord::Dom7;
    }
    c.module->setPattern(pattern);
    c.grid->poll();
}

} // namespace

TEST(StepGridChordNames, ALongNameShortensAlongTheLeadSheetLadderToItsRootNeverToAnEllipsis) {
    // G#m7b5, the half-diminished seventh on G#: G#o7 (o-slash), G#o, G#.
    const auto halfDim = labelOn(SequencerChord::HalfDim7, 56);
    EXPECT_EQ(halfDim.name, "G#m7b5");
    EXPECT_EQ(shownAsItNarrows(halfDim),
              (std::vector<juce::String>{"G#m7b5", "G#" + kHalfDim + "7", "G#" + kHalfDim, "G#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::MinMaj7, 54)),
              (std::vector<juce::String>{"F#mMaj7", "F#mM7", "F#m", "F#-", "F#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Maj7, 62)), (std::vector<juce::String>{"Dmaj7", "DM7", "D"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Dim7, 61)),
              (std::vector<juce::String>{"C#dim7", "C#" + kDim + "7", "C#" + kDim, "C#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Sus4, 60)), (std::vector<juce::String>{"Csus4", "Csus", "C"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Min7, 57)), (std::vector<juce::String>{"Am7", "Am", "A-", "A"}));
    // A chord with no shorter standard symbol goes straight to its triad, then its root.
    EXPECT_EQ(labelOn(SequencerChord::Add9, 59).shorter, (std::vector<juce::String>{"B"}));
    EXPECT_EQ(labelOn(SequencerChord::Minor, 59).shorter, (std::vector<juce::String>{"B-", "B"}));
    // A single note keeps its octave until it has to go; "G#2 5ths" never becomes "G#5", which reads as a note.
    EXPECT_EQ(labelOn(SequencerChord::Unison, 56).shorter, (std::vector<juce::String>{"G#"}));
    EXPECT_EQ(labelOn(SequencerChord::Fifths, 56).name, "G#2 5ths");
    EXPECT_EQ(labelOn(SequencerChord::Fifths, 56).shorter, (std::vector<juce::String>{"G# 5ths", "G#"}));
    // Narrower than the root: the root is still shown whole.
    EXPECT_EQ(shortChordName(halfDim, 1.0f), "G#");
}

TEST(StepGridChordNames, TheFullNameAndNumeralAreSpokenWhateverTheColumnShows) {
    const auto label = labelOn(SequencerChord::ScaleSeventh, 59, synth::makeScale(0, 0));
    EXPECT_EQ(label.name, "Bm7b5");
    EXPECT_EQ(label.spoken(), "Bm7b5 (vii" + kHalfDim + "7)");
    EXPECT_EQ(labelOn(SequencerChord::Dom7, 55).spoken(), "G7") << "no scale, no numeral";
}

// Guard (kind layout-overlap): at every column width from 22 px (where labels start) to 80 px, whole and fractional,
// on every theme, at three spreads of pitch, a chord label's pill (its drawn outer edge, and so its hit area inside it)
// stands kChordPillGap clear of the step's focus ring on all four sides, so hover pill and ring never touch and the
// pill never reaches the column border or the next column; and every chord name on every root, measured with the app's
// own font, inside the pill's outline, shows whole when it fits, else a rung of its ladder that fits, never an ellipsis
// and never less than its whole root, which must itself fit the narrowest pill; a column too narrow for that (just
// above 22 px on Daylight) draws no labels. Regression test for FRO2419: the pad was 1 px, so the hover
// pill's outline sat on the column border and the ring, and a narrow name was cut to "G#..." by character.
TEST(StepGridFocusRing, EveryChordLabelStaysInsideItsColumnAtEveryColumnWidthAndEveryChordNameFitsIt) {
    using synth::ui::stepgrid::kChordPillGap;
    using synth::ui::stepgrid::kColumns;
    using synth::ui::stepgrid::kGutterWidth;
    using synth::ui::stepgrid::kStepRingInset;
    SeqCard c("Poly Sequencer");
    auto* steps = dynamic_cast<juce::AudioParameterInt*>(findParameterByID(c.module, "steps"));
    ASSERT_NE(steps, nullptr);
    *steps = 16;
    const auto labels = everyChordLabel();
    const int narrowest = kGutterWidth + 2 + kColumns * 22, widest = kGutterWidth + 2 + kColumns * 80;
    constexpr float kEps = 0.001f;

    for (const auto& theme : stepGridTestThemes()) {
        AppLookAndFeel laf;
        laf.applyTheme(theme);
        c.grid->setLookAndFeel(&laf);
        const float ring = kStepRingInset + synth::ui::focusRingThickness(theme);
        float narrowestRoom = 1.0e9f, widestRoot = 0.0f;
        double firstLabelledColumn = 1.0e9;
        std::vector<float> rooms;
        for (const auto& spread : pitchSpreads()) {
            setPitches(c, spread);
            // Every third width: with 16 columns that crosses every sixteenth of a pixel of column width.
            for (int width = narrowest; width <= widest; width += 3) {
                c.grid->setSize(width, c.grid->currentLayoutHeight());
                c.grid->poll();
                const double column = (double)(width - kGutterWidth - 2) / kColumns;
                if (c.grid->chordPillBounds(0).isEmpty()) {
                    // A column too narrow to hold the widest root inside its pill shows no labels at all; that is
                    // only ever just above 22 px, and never on a dark theme.
                    EXPECT_LT(column, 24.0) << theme.name << ", grid " << width << ": labels are drawn";
                    EXPECT_FALSE(theme.isDark) << theme.name << ", grid " << width << ": labels are drawn";
                    continue;
                }
                firstLabelledColumn = std::min(firstLabelledColumn, column);
                for (int step = 0; step < kColumns; ++step) {
                    const auto where = theme.name + ", grid " + juce::String(width) + ", step " + juce::String(step);
                    const auto pill = c.grid->chordPillBounds(step);
                    ASSERT_FALSE(pill.isEmpty()) << where;
                    ASSERT_TRUE(pill.contains(c.grid->chordLabelBounds(step).toFloat())) << where << ": hit area";
                    const auto ringInner = c.grid->cellBounds(SequencerLane::Pitch, step).toFloat().reduced(ring);
                    EXPECT_GE(pill.getX() - ringInner.getX(), kChordPillGap - kEps) << where << ": left gap to ring";
                    EXPECT_GE(ringInner.getRight() - pill.getRight(), kChordPillGap - kEps) << where << ": right";
                    EXPECT_GE(pill.getY() - ringInner.getY(), kChordPillGap - kEps) << where << ": top gap to ring";
                    EXPECT_GE(ringInner.getBottom() - pill.getBottom(), kChordPillGap - kEps) << where << ": bottom";
                    if (step + 1 < kColumns)
                        EXPECT_LT(pill.getRight(), c.grid->chordPillBounds(step + 1).getX()) << where << ": neighbour";
                    // The name is fitted inside the pill's outline (chordTextRoom), not to its outer edge.
                    const float room = c.grid->chordTextRoom(step);
                    EXPECT_LE(room, pill.getWidth() - 2.0f * synth::ui::stepgrid::kChordPillTextInset) << where;
                    EXPECT_FLOAT_EQ(room, c.grid->chordTextRoom(0)) << where << ": a chord reads the same everywhere";
                    rooms.push_back(room);
                    narrowestRoom = std::min(narrowestRoom, room);
                }
            }
        }
        std::sort(rooms.begin(), rooms.end());
        rooms.erase(std::unique(rooms.begin(), rooms.end()), rooms.end());
        for (const float room : rooms) {
            for (const auto& label : labels) {
                const auto shown = shortChordName(label, room);
                const auto root = label.shorter.empty() ? label.name : label.shorter.back();
                widestRoot = std::max(widestRoot, textWidth(root));
                const auto where = theme.name + ": " + label.name + " in a " + juce::String(room) + " px pill";
                EXPECT_LE(textWidth(shown), room) << where << " shows " << shown << ", wider than the pill";
                EXPECT_FALSE(shown.containsChar(0x2026) || shown.contains("...")) << where << ": an ellipsis";
                EXPECT_TRUE(shown == label.name ||
                            std::find(label.shorter.begin(), label.shorter.end(), shown) != label.shorter.end())
                    << where << " shows " << shown << ", not a rung of its ladder";
                EXPECT_TRUE(shown.startsWith(root)) << where << " shows " << shown << ", less than the root " << root;
                const auto compact = compactQualityRung(label);
                if (compact.isNotEmpty() && textWidth(compact) <= room)
                    EXPECT_NE(shown, root) << where << ": a chord with a quality mark that fits (" << compact
                                           << ") shows its bare root, which reads as a major chord";
                if (textWidth(label.name) <= room)
                    EXPECT_EQ(shown, label.name) << where << ": a name that fits is shown whole";
            }
        }
        std::cout << "[chord labels] " << theme.name << ": labels from " << firstLabelledColumn
                  << " px columns, narrowest text room " << narrowestRoom << " px, widest root " << widestRoot
                  << " px\n";
        EXPECT_LE(widestRoot, narrowestRoom) << theme.name << ": every root fits the narrowest pill";
        EXPECT_EQ(widestRoot, synth::ui::stepgrid::widestRootWidth()) << theme.name;
        c.grid->setLookAndFeel(nullptr);
    }
}

// Preferences > Chord symbols, Lead sheet: the jazz marks, each name still shortening to its triad mark and its root
// at every width, and the picker's chips and the spoken name following the style.
TEST(StepGridChordNames, LeadSheetStyleWritesTheJazzMarksAndStillShortensToTheRoot) {
    StyleGuard guard(ChordSymbolStyle::leadSheet);
    EXPECT_EQ(labelOn(SequencerChord::Maj7, 62).name, "D" + kDelta + "7");
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Maj7, 62)),
              (std::vector<juce::String>{"D" + kDelta + "7", "D"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::HalfDim7, 56)),
              (std::vector<juce::String>{"G#" + kHalfDim + "7", "G#" + kHalfDim, "G#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Min7, 57)), (std::vector<juce::String>{"A-7", "A-", "A"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::MinMaj7, 54)),
              (std::vector<juce::String>{"F#-" + kDelta + "7", "F#-", "F#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Dim, 60)), (std::vector<juce::String>{"C" + kDim, "C"}));
    EXPECT_EQ(labelOn(SequencerChord::Dom7, 55).name, "G7") << "a dominant seventh reads the same in both styles";
    EXPECT_EQ(labelOn(SequencerChord::Minor, 59).name, "B-");
    EXPECT_EQ(labelOn(SequencerChord::Add9, 59).name, "Badd9");

    const auto cMajor = synth::makeScale(0, 0);
    const auto content = synth::ui::stepgrid::chordPickerContent(60, cMajor);
    EXPECT_EQ(content.rows[1].chips[0].name, "C" + kDelta + "7") << "the Seventh chip follows the style";
    EXPECT_EQ(labelOn(SequencerChord::ScaleSeventh, 59, cMajor).spoken(), "B" + kHalfDim + "7 (vii" + kHalfDim + "7)");

    synth::ui::stepgrid::setChordSymbolStyle(ChordSymbolStyle::standard);
    EXPECT_EQ(labelOn(SequencerChord::Maj7, 62).name, "Dmaj7");
    EXPECT_EQ(synth::ui::stepgrid::chordPickerContent(60, cMajor).rows[1].chips[0].name, "Cmaj7");
    EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyleFromString("garbage"), ChordSymbolStyle::standard);
    EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyleFromString(
                  synth::ui::stepgrid::chordSymbolStyleToString(ChordSymbolStyle::leadSheet)),
              ChordSymbolStyle::leadSheet);
}

// A style change reaches a Poly Sequencer card that is already on screen: its names repaint within a tick.
TEST(StepGridChordNames, ACardOnScreenRepaintsItsNamesWhenTheStyleChanges) {
    StyleGuard guard(ChordSymbolStyle::standard);
    SeqCard c("Poly Sequencer");
    auto pattern = c.module->getPattern();
    pattern.steps[0].chord = SequencerChord::Maj7;
    pattern.steps[0].pitch = 62;
    c.module->setPattern(pattern);
    c.grid->poll();
    synth::ui::stepgrid::setChordSymbolStyle(ChordSymbolStyle::leadSheet);
    juce::DynamicObject state;
    c.grid->poll();
    c.grid->addTestModeState(state);
    EXPECT_TRUE(state.getProperty("chordNamesShown").toString().startsWith("D" + kDelta + "7"))
        << state.getProperty("chordNamesShown").toString();
}
