// StepGridChordLabelFitTests.cpp -- a Poly Sequencer chord name in a narrow column: it shortens along the lead-sheet
// ladder (full name, short symbol, triad, root) and never to an ellipsis, its hover pill stands clear of the
// column's focus ring at every column width and on every theme, and the rendered name keeps clear space inside the
// pill's (and a picker chip's) rounded outline.
#include "../../Layout/FadeVisibilityTestGuard.h"
#include "Music/MusicalScale.h"
#include "StepGridCardFixture.h"
#include "UI/Layout/FocusRing.h"
#include "UI/ModuleViews/StepGrid/StepGridChordPicker.h"
#include "UI/ModuleViews/StepGrid/StepGridChords.h"
#include "UI/ModuleViews/StepGrid/StepGridModel.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ControlEdge.h"
#include "UI/Theme/Theme.h"
#include <cmath>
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
// chord, whose bare root is correct. Read off the name's suffix after the root (the label's last rung), in every style.
juce::String compactQualityRung(const ChordLabel& label) {
    if (label.shorter.empty())
        return {};
    const auto root = label.shorter.back();
    if (!label.name.startsWith(root))
        return {};
    const auto suffix = label.name.substring(root.length());
    if (suffix == "m7b5" || suffix == "min7b5" || suffix.startsWith(kHalfDim))
        return root + kHalfDim;
    if (suffix == "dim7" || suffix == "dim" || suffix.startsWith(kDim))
        return root + kDim;
    if (suffix == "maj7#5" || suffix == "aug" || suffix.startsWith("+"))
        return root + "+";
    if (suffix.startsWith("m") && !suffix.startsWith("maj"))
        return root + "-"; // m, m7, m6, madd9, mMaj7, mM7, min, min7, min6, minadd9, minMaj7
    if (suffix.startsWith("-"))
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
    for (const auto style : synth::ui::stepgrid::kChordSymbolStyles) {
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

juce::Image render(juce::Component& component) {
    juce::Image image(juce::Image::ARGB, juce::jmax(1, component.getWidth()), juce::jmax(1, component.getHeight()),
                      true, juce::SoftwareImageType());
    juce::Graphics g(image);
    component.paintEntireComponent(g, false);
    return image;
}

// How far `p` stands inside the rounded rectangle `r` (corner radius `radius`); negative outside.
float depthInside(juce::Point<float> p, juce::Rectangle<float> r, float radius) {
    const float qx = std::abs(p.x - r.getCentreX()) - (r.getWidth() * 0.5f - radius);
    const float qy = std::abs(p.y - r.getCentreY()) - (r.getHeight() * 0.5f - radius);
    const float outside = std::hypot(std::max(qx, 0.0f), std::max(qy, 0.0f));
    return -(outside + std::min(std::max(qx, qy), 0.0f) - radius);
}

bool differs(juce::Colour a, juce::Colour b) {
    const auto d = [](juce::uint8 x, juce::uint8 y) { return std::abs((int)x - (int)y); };
    return std::max({d(a.getRed(), b.getRed()), d(a.getGreen(), b.getGreen()), d(a.getBlue(), b.getBlue())}) > 48;
}

struct Ink {
    float minDepth = 1.0e9f; ///< The shallowest ink pixel centre, inside the outline.
    juce::Rectangle<int> box;
    int pixels = 0;
};

// The ink within `region` (whatever differs from `isInk`), measured against the rounded outline `outline`.
template <typename IsInk>
Ink measure(const juce::Image& image, juce::Rectangle<int> region, juce::Rectangle<float> outline, float radius,
            IsInk isInk) {
    Ink ink;
    region = region.getIntersection(image.getBounds());
    for (int y = region.getY(); y < region.getBottom(); ++y)
        for (int x = region.getX(); x < region.getRight(); ++x)
            if (isInk(x, y)) {
                ink.minDepth = std::min(ink.minDepth, depthInside({(float)x + 0.5f, (float)y + 0.5f}, outline, radius));
                ink.box = ink.box.isEmpty() ? juce::Rectangle<int>(x, y, 1, 1) : ink.box.getUnion({x, y, 1, 1});
                ++ink.pixels;
            }
    return ink;
}

void setPattern(SeqCard& c, const std::vector<std::pair<SequencerChord, int>>& steps) {
    auto pattern = c.module->getPattern();
    for (size_t s = 0; s < steps.size(); ++s) {
        pattern.steps[s].chord = steps[s].first;
        pattern.steps[s].pitch = (std::uint8_t)steps[s].second;
        pattern.steps[s].on = true;
    }
    c.module->setPattern(pattern);
    c.grid->poll();
}

// Every chord on every root, 16 to a render, so each name appears once.
std::vector<std::vector<std::pair<SequencerChord, int>>> everyChordOnEveryRoot() {
    std::vector<std::pair<SequencerChord, int>> all;
    for (int chord = 0; chord < synth::kSequencerChordCount; ++chord)
        for (int root = 0; root < 12; ++root)
            all.emplace_back((SequencerChord)chord, 48 + root);
    std::vector<std::vector<std::pair<SequencerChord, int>>> pages;
    for (size_t i = 0; i < all.size(); i += 16)
        pages.emplace_back(all.begin() + (long)i, all.begin() + (long)std::min(all.size(), i + 16));
    return pages;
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
    EXPECT_EQ(label.spoken(), "Bm7b5, chord vii" + kHalfDim + "7 of C major");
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
                    // only ever a little above 22 px (a little more on Daylight, whose ring is thicker).
                    EXPECT_LT(column, theme.isDark ? 25.0 : 27.0) << theme.name << ", grid " << width << ": no labels";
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
                    // The note bar stands inside the ring with a gap on its left and right, and the pill keeps
                    // kChordPillNoteGap of clear air above or below it, on every row.
                    const auto bar = c.grid->pitchBarBoundsForTest(step);
                    ASSERT_FALSE(bar.isEmpty()) << where;
                    EXPECT_GE(bar.getX() - ringInner.getX(), kChordPillGap - kEps) << where << ": bar left of ring";
                    EXPECT_GE(ringInner.getRight() - bar.getRight(), kChordPillGap - kEps) << where << ": bar right";
                    const float above = bar.getY() - pill.getBottom(), below = pill.getY() - bar.getBottom();
                    EXPECT_GE(std::max(above, below), synth::ui::stepgrid::kChordPillNoteGap - kEps)
                        << where << ": pill " << pill.toString() << " vs bar " << bar.toString();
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
    EXPECT_EQ(labelOn(SequencerChord::ScaleSeventh, 59, cMajor).spoken(),
              "B" + kHalfDim + "7, chord vii" + kHalfDim + "7 of C major");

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

// The minus is reachable in the default Standard style (the last rung before the bare root) and, chosen as a
// style, in Lead sheet; the card's tip names the style and where to change it.
TEST(StepGridChordNames, AMinorChordShowsTheMinusWhereItsMRungNoLongerFitsAndTheTipSaysHowToChooseLeadSheet) {
    {
        StyleGuard guard(ChordSymbolStyle::standard);
        const auto minor = labelOn(SequencerChord::Minor, 54);
        ASSERT_EQ(minor.name, "F#m");
        ASSERT_LT(textWidth("F#-"), textWidth("F#m")) << "the minus is the narrower rung";
        const float between = (textWidth("F#-") + textWidth("F#m")) * 0.5f;
        EXPECT_EQ(shortChordName(minor, between), "F#-");
        EXPECT_EQ(shortChordName(minor, textWidth("F#m")), "F#m");
        EXPECT_EQ(shortChordName(minor, textWidth("F#-") - 0.5f), "F#") << "never a bare root before the minus";
        const auto seventh = labelOn(SequencerChord::Min7, 54);
        EXPECT_EQ(shortChordName(seventh, between), "F#-") << "a minor seventh steps m7, m, minus too";
    }
    {
        StyleGuard guard(ChordSymbolStyle::leadSheet);
        EXPECT_EQ(labelOn(SequencerChord::Min7, 54).name, "F#-7");
        EXPECT_EQ(shortChordName(labelOn(SequencerChord::Min7, 54), textWidth("F#-") + 0.5f), "F#-");
        EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyleHint(),
                  "Chord symbols: Lead sheet (change in Preferences or Cmd+K)");
    }
    for (const auto style : synth::ui::stepgrid::kChordSymbolStyles) {
        StyleGuard guard(style);
        EXPECT_TRUE(synth::ui::stepgrid::chordSymbolStyleHint().contains(
            synth::ui::stepgrid::chordSymbolStyleShortName(style)));
    }
}

// Preferences > Chord symbols, Spelled out: min for minor (F#min7, G#min7b5), each name keeping its own spelling on the
// narrow rungs (F#min) before the minus and the root; dim and aug step down to their marks.
TEST(StepGridChordNames, SpelledOutStyleWritesMinAndKeepsItOnTheNarrowRungs) {
    StyleGuard guard(ChordSymbolStyle::spelledOut);
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Min7, 54)),
              (std::vector<juce::String>{"F#min7", "F#min", "F#-", "F#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::HalfDim7, 56)),
              (std::vector<juce::String>{"G#min7b5", "G#" + kHalfDim + "7", "G#" + kHalfDim, "G#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Maj7, 62)), (std::vector<juce::String>{"Dmaj7", "D"}))
        << "no M7 rung: that is the Compact style's spelling";
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Dim, 60)), (std::vector<juce::String>{"Cdim", "C" + kDim, "C"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Aug, 57)), (std::vector<juce::String>{"Aaug", "A+", "A"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Minor, 59)), (std::vector<juce::String>{"Bmin", "B-", "B"}));
    EXPECT_EQ(labelOn(SequencerChord::MinMaj7, 54).name, "F#minMaj7");
    EXPECT_EQ(labelOn(SequencerChord::Dom7, 55).name, "G7") << "a dominant seventh reads the same in every style";

    const auto cMajor = synth::makeScale(0, 0);
    EXPECT_EQ(synth::ui::stepgrid::chordPickerContent(62, cMajor).rows[1].chips[0].name, "Dmin7")
        << "the Seventh chip follows the style";
    EXPECT_EQ(labelOn(SequencerChord::ScaleSeventh, 62, cMajor).spoken(), "Dmin7, chord ii7 of C major");
}

// Compact: the chart marks (DM7, F#m7, G#o-slash 7, C degree, A+), stepping down without leaving them.
TEST(StepGridChordNames, CompactStyleWritesTheChartMarksAndStillShortensToTheRoot) {
    StyleGuard guard(ChordSymbolStyle::compact);
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Maj7, 62)), (std::vector<juce::String>{"DM7", "D"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Min7, 54)),
              (std::vector<juce::String>{"F#m7", "F#m", "F#-", "F#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::HalfDim7, 56)),
              (std::vector<juce::String>{"G#" + kHalfDim + "7", "G#" + kHalfDim, "G#"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Dim, 60)), (std::vector<juce::String>{"C" + kDim, "C"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Aug, 57)), (std::vector<juce::String>{"A+", "A"}));
    EXPECT_EQ(shownAsItNarrows(labelOn(SequencerChord::Minor, 59)), (std::vector<juce::String>{"Bm", "B-", "B"}));
    EXPECT_EQ(labelOn(SequencerChord::MinMaj7, 54).name, "F#mM7");

    const auto cMajor = synth::makeScale(0, 0);
    EXPECT_EQ(synth::ui::stepgrid::chordPickerContent(60, cMajor).rows[1].chips[0].name, "CM7");
    EXPECT_EQ(labelOn(SequencerChord::ScaleSeventh, 59, cMajor).spoken(),
              "B" + kHalfDim + "7, chord vii" + kHalfDim + "7 of C major");
}

// Every style's saved name reads back as that style, and each has its own menu item.
TEST(StepGridChordNames, EveryStyleRoundTripsThroughItsSavedNameAndHasItsOwnMenuItem) {
    juce::StringArray names, items;
    for (const auto style : synth::ui::stepgrid::kChordSymbolStyles) {
        const auto saved = synth::ui::stepgrid::chordSymbolStyleToString(style);
        EXPECT_EQ(synth::ui::stepgrid::chordSymbolStyleFromString(saved), style) << saved;
        names.addIfNotAlreadyThere(saved);
        items.addIfNotAlreadyThere(synth::ui::stepgrid::chordSymbolStyleMenuName(style));
    }
    EXPECT_EQ(names.size(), 4);
    EXPECT_EQ(items.size(), 4);
    EXPECT_EQ(items[0], "Standard (Cmaj7, Cm7, Cm7b5)") << "the default leads the menu";
}

// Motion: a style change on a card on screen cross-fades every name from its old spelling to its new one (the chord on
// the step, never the last glide's), instead of swapping them in one frame.
TEST(StepGridChordNames, AStyleChangeCrossFadesTheNamesFromTheOldSpelling) {
    StyleGuard guard(ChordSymbolStyle::standard);
    FadeAnimateGuard animate; // the fixture's card is never shown, and a fade only starts on a card that can animate
    SeqCard c("Poly Sequencer");
    c.grid->setSize(900, c.grid->currentLayoutHeight()); // wide enough for the full F#min7, not the F#- fallback
    auto pattern = c.module->getPattern();
    pattern.steps[0].chord = SequencerChord::Min7;
    pattern.steps[0].pitch = 54;
    c.module->setPattern(pattern);
    c.grid->poll();
    synth::ui::stepgrid::setChordSymbolStyle(ChordSymbolStyle::spelledOut);
    c.grid->poll();
    juce::DynamicObject state;
    c.grid->addTestModeState(state);
    EXPECT_EQ(state.getProperty("chordSymbolStyle").toString(), "spelledOut");
    EXPECT_EQ(state.getProperty("chordStyleFadeFrom").toString(), "standard") << "the names fade from Standard";
    EXPECT_TRUE(state.getProperty("chordNamesShown").toString().startsWith("F#min"))
        << state.getProperty("chordNamesShown").toString();
}

// Regression test for FRO2860: some names (G#m7b5, F#m, C#dim) touched the rounded pill's outline, which the fit
// ignored (it fitted the advance width to a pill with a full round end and a 1 px inset). Every chord name, in all four
// styles, on every theme at column widths 22 to 80, stays at least 1 px inside the pill's rounded outline.
TEST(StepGridChordNames, EveryChordNameStaysClearOfItsPillOutlineInEveryStyleThemeAndColumnWidth) {
    using synth::ui::stepgrid::kChordPillRadius;
    using synth::ui::stepgrid::kColumns;
    using synth::ui::stepgrid::kGutterWidth;
    SeqCard c("Poly Sequencer");
    auto* steps = dynamic_cast<juce::AudioParameterInt*>(findParameterByID(c.module, "steps"));
    ASSERT_NE(steps, nullptr);
    *steps = 16;
    const auto pages = everyChordOnEveryRoot();
    int measured = 0;
    for (const auto style : synth::ui::stepgrid::kChordSymbolStyles) {
        StyleGuard guard(style);
        for (const auto& theme : stepGridTestThemes()) {
            AppLookAndFeel laf;
            laf.applyTheme(theme);
            c.grid->setLookAndFeel(&laf);
            for (const int column : {22, 24, 26, 28, 30, 34, 40, 52, 64, 80}) {
                c.grid->setSize(kGutterWidth + 2 + kColumns * column, c.grid->currentLayoutHeight());
                for (const auto& page : pages) {
                    setPattern(c, page);
                    const auto image = render(*c.grid);
                    for (int step = 0; step < (int)page.size(); ++step) {
                        const auto pill = c.grid->chordPillBounds(step);
                        if (pill.isEmpty())
                            continue; // too narrow a column shows no names
                        const auto where = juce::String(synth::ui::stepgrid::chordSymbolStyleToString(style)) + ", " +
                                           theme.name + ", " + juce::String(column) + " px columns, " +
                                           synth::ui::stepgrid::chordLabelFor(page[(size_t)step].first,
                                                                              page[(size_t)step].second, {}, 7u, step)
                                               .name;
                        const int bgX =
                            (int)std::floor(pill.getX()) - 1; // the lane beside the pill: its rows differ in shade
                        const auto ink = measure(
                            image, pill.getSmallestIntegerContainer().expanded(1), pill, kChordPillRadius,
                            [&](int x, int y) { return differs(image.getPixelAt(x, y), image.getPixelAt(bgX, y)); });
                        ASSERT_GT(ink.pixels, 0) << where << ": no name drawn";
                        EXPECT_GE(ink.minDepth, 1.0f) << where << ": text ink " << ink.box.toString()
                                                      << " is closer than 1 px to the pill " << pill.toString();
                        ++measured;
                    }
                }
            }
            c.grid->setLookAndFeel(nullptr);
        }
    }
    EXPECT_GT(measured, 1000);
}

// The picker's chips: the same clear space inside the 4 px rounded chip, in every style and theme.
TEST(StepGridChordNames, EveryChipNameStaysClearOfItsChipOutlineInEveryStyleAndTheme) {
    const auto cMajor = synth::makeScale(0, 0);
    int measured = 0;
    for (const auto style : synth::ui::stepgrid::kChordSymbolStyles) {
        StyleGuard guard(style);
        for (const auto& theme : stepGridTestThemes()) {
            AppLookAndFeel laf;
            laf.applyTheme(theme);
            for (int root = 48; root < 60; ++root) {
                const auto content = synth::ui::stepgrid::chordPickerContent(root, cMajor);
                synth::ui::StepGridChordPicker picker(content, SequencerChord::Random);
                picker.setLookAndFeel(&laf);
                picker.setSize(synth::ui::StepGridChordPicker::kWidth, 600);
                const auto image = render(picker);
                // What an empty chip looks like: its fill and 1 px border, drawn as the picker draws them.
                juce::Image empty(juce::Image::ARGB, image.getWidth(), image.getHeight(), true,
                                  juce::SoftwareImageType());
                {
                    juce::Graphics g(empty);
                    g.fillAll(theme.colors.surfaceHi);
                    for (int r = 0; r < (int)content.rows.size(); ++r)
                        for (int k = 0; k < (int)content.rows[(size_t)r].chips.size(); ++k) {
                            const auto bounds = picker.chipBounds(r, k).toFloat();
                            g.setColour(theme.colors.surface);
                            g.fillRoundedRectangle(bounds, 4.0f);
                            g.setColour(synth::theme::controlEdge(theme.colors, theme.colors.surface));
                            g.drawRoundedRectangle(bounds.reduced(0.5f), 4.0f, 1.0f);
                        }
                }
                for (int r = 0; r < (int)content.rows.size(); ++r)
                    for (int k = 0; k < (int)content.rows[(size_t)r].chips.size(); ++k) {
                        if (content.rows[(size_t)r].chips[(size_t)k].chord == SequencerChord::Random)
                            continue; // the current chord's chip is lit
                        const auto chip = picker.chipBounds(r, k);
                        const auto ink = measure(image, chip, chip.toFloat(), 4.0f, [&](int x, int y) {
                            return differs(image.getPixelAt(x, y), empty.getPixelAt(x, y));
                        });
                        const auto where = theme.name + ", chip " + content.rows[(size_t)r].chips[(size_t)k].name;
                        ASSERT_GT(ink.pixels, 0) << where;
                        EXPECT_GE(ink.minDepth, 1.0f)
                            << where << ": text ink " << ink.box.toString() << " in chip " << chip.toString();
                        ++measured;
                    }
                picker.setLookAndFeel(nullptr);
            }
        }
    }
    EXPECT_GT(measured, 500);
}

// Regression test for FRO2852: the pill drew the roman numeral beside the name; a lone "I" read as a stray stroke. The
// pill now holds the name alone, centred; the numeral lives in the tooltip and the screen-reader text, in words.
TEST(StepGridChordNames, TheChordPillShowsTheNameAloneAndTheNumeralIsSpokenInWords) {
    SeqCard c("Poly Sequencer");
    c.useOwnKey();
    c.setChoice("scale", "Major");
    setPattern(c, {{SequencerChord::ScaleTriad, 60}});
    c.grid->setSize(synth::ui::stepgrid::kGutterWidth + 2 + synth::ui::stepgrid::kColumns * 40,
                    c.grid->currentLayoutHeight());
    c.grid->poll();
    const auto pill = c.grid->chordPillBounds(0);
    ASSERT_FALSE(pill.isEmpty());
    const auto image = render(*c.grid);
    const int bgX = (int)std::floor(pill.getX()) - 1; // the lane beside the pill: its rows differ in shade
    const auto ink = measure(image, pill.getSmallestIntegerContainer(), pill, synth::ui::stepgrid::kChordPillRadius,
                             [&](int x, int y) { return differs(image.getPixelAt(x, y), image.getPixelAt(bgX, y)); });
    ASSERT_GT(ink.pixels, 0);
    const int nameWidth = (int)std::ceil(AppLookAndFeel::uiTextWidth("C", 11.0f));
    EXPECT_LE(ink.box.getWidth(), nameWidth) << "only the C is drawn, no numeral beside it: " << ink.box.toString();
    EXPECT_LE(std::abs((float)ink.box.getCentreX() - pill.getCentreX()), 1.0f) << "the name is centred in the pill";

    const auto label =
        synth::ui::stepgrid::chordLabelFor(SequencerChord::ScaleTriad, 60, synth::makeScale(0, 0), 7u, 0);
    EXPECT_EQ(label.name, "C");
    EXPECT_EQ(label.numeral, "I");
    EXPECT_EQ(label.spoken(), "C, chord I of C major");
    EXPECT_NE(c.grid->describeFocus().indexOf(", C, chord I of C major, "), -1) << c.grid->describeFocus();
}
