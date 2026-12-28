// Concern: the piano roll's offered fixes: which header buttons light for a hummed clip, the dashed preview, what a
// press does, its undo, and how the lights come and go. The panels and menu rows are in PianoRollFixPanelsTests.cpp,
// the maths in Tests/Timeline/ClipFixesTests.cpp.

#include "PianoRollFixesFixture.h"

#include "../Theme/ThemeSweep/ThemeSweepSupport.h"
#include "UI/Layout/HeaderMoreButton.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/Suggested.h"
#include "UI/Theme/BuiltInThemes.h"

namespace {
const std::vector<bool> kNone(4, false);
const std::vector<bool> kThree{true, true, true, false};
} // namespace

TEST(PianoRollFixes, OnlyAnOfferLightsButtonsAndAnotherClipPutsThemOut) {
    OfferFixture t;
    EXPECT_EQ(t.lit(), kNone) << "opening a clip the normal way lights nothing";
    t.offer();
    EXPECT_EQ(t.lit(), kThree);
    const auto other = t.f.doc.addClip(t.track, 8.0, 4.0, "Other");
    t.f.open(other);
    EXPECT_EQ(t.lit(), kNone);
    t.f.open(t.clip);
    EXPECT_EQ(t.lit(), kNone);
    t.offer();
    t.f.roll.closeRoll();
    EXPECT_FALSE(t.fixes().lights().anyLit());
}

TEST(PianoRollFixes, ASnappedConversionOnlyOffersFunctions) {
    OfferFixture t;
    t.fixes().offer({true, false, false});
    EXPECT_EQ(t.lit(), (std::vector<bool>{false, false, true, false}));
}

TEST(PianoRollFixes, ThePreviewShowsExactlyWhatThePressWrites) {
    for (const auto chip : {Chip::Quantise, Chip::QuantisePitches}) {
        OfferFixture t;
        t.offer();
        const auto before = t.notes();
        t.point(chip);
        const auto ghosts = t.fixes().lights().ghosts();
        ASSERT_FALSE(ghosts.empty());
        EXPECT_TRUE(sameNotes(t.notes(), before)) << "pointing changes nothing";
        t.click(chip);
        std::size_t moved = 0;
        const auto after = t.notes();
        ASSERT_EQ(after.size(), before.size());
        for (std::size_t i = 0; i < after.size(); ++i) {
            if (after[i].pitch == before[i].pitch && after[i].startBeat == before[i].startBeat &&
                after[i].lengthBeats == before[i].lengthBeats)
                continue;
            ++moved;
            const synth::ui::FixGhost landed{after[i].startBeat, after[i].lengthBeats, after[i].pitch, false};
            EXPECT_NE(std::find(ghosts.begin(), ghosts.end(), landed), ghosts.end()) << "note " << i;
        }
        EXPECT_EQ(moved, ghosts.size());
        EXPECT_FALSE(t.fixes().isLit(chip)) << "a used light goes";
        EXPECT_TRUE(t.fixes().lights().ghosts().empty());
    }
}

TEST(PianoRollFixes, PointingAwayOrAtAPlainButtonShowsNoPreview) {
    OfferFixture t;
    t.offer();
    t.point(Chip::QuantisePitches);
    EXPECT_FALSE(t.fixes().lights().ghosts().empty());
    t.point(Chip::QuantiseLength);
    EXPECT_TRUE(t.fixes().lights().ghosts().empty());
    t.point(Chip::Functions);
    const auto& ghosts = t.fixes().lights().ghosts();
    EXPECT_TRUE(std::any_of(ghosts.begin(), ghosts.end(), [](const auto& g) { return g.goes; }))
        << "the stray is marked as going";
    t.pointAway();
    EXPECT_TRUE(t.fixes().lights().ghosts().empty());
}

TEST(PianoRollFixes, TwoFixesUndoOneByOneAndTheLightsComeBack) {
    OfferFixture t;
    t.offer();
    const auto sung = t.notes();
    t.click(Chip::QuantisePitches);
    const auto fitted = t.notes();
    t.click(Chip::Quantise);
    EXPECT_EQ(t.lit(), (std::vector<bool>{false, false, true, false}));
    t.undo();
    EXPECT_TRUE(sameNotes(t.notes(), fitted));
    EXPECT_EQ(t.lit(), (std::vector<bool>{true, false, true, false}));
    t.undo();
    EXPECT_TRUE(sameNotes(t.notes(), sung));
    EXPECT_EQ(t.lit(), kThree);
    EXPECT_FALSE(t.f.undo.canUndo());
    t.click(Chip::Quantise); // the notes an undo brought back are selected: the fix is still for the whole clip
    for (const auto& note : t.notes())
        EXPECT_NEAR(note.startBeat * 2.0, std::round(note.startBeat * 2.0), 1.0e-9);
}

TEST(PianoRollFixes, ALitQuantiseUsesTheSuitedGridAndAPlainOneFollowsSnap) {
    OfferFixture t; // the roll's Snap is a quarter note, the hum is in eighths
    t.offer();
    t.click(Chip::Quantise);
    const auto offBeat = [&] {
        const auto notes = t.notes();
        return std::count_if(notes.begin(), notes.end(),
                             [](const auto& n) { return std::abs(n.startBeat - std::round(n.startBeat)) > 0.01; });
    };
    EXPECT_GT(offBeat(), 0);
    t.click(Chip::Quantise);
    EXPECT_EQ(offBeat(), 0) << "with its light out the button does what it always did";
}

TEST(PianoRollFixes, TheKeysUseALitFixLikeItsButton) {
    OfferFixture byKey, byButton;
    byKey.offer();
    byButton.offer();
    EXPECT_TRUE(byKey.f.roll.keyPressed(juce::KeyPress('q', juce::ModifierKeys(), 0)));
    byButton.click(Chip::Quantise);
    ASSERT_EQ(byKey.notes().size(), byButton.notes().size());
    for (std::size_t i = 0; i < byKey.notes().size(); ++i)
        EXPECT_DOUBLE_EQ(byKey.notes()[i].startBeat, byButton.notes()[i].startBeat);
}

TEST(PianoRollFixes, ATooltipSaysWhatALitButtonWouldDo) {
    OfferFixture t;
    const auto tip = [&](Chip chip) { return t.f.roll.getTooltipFor(t.f.roll.getHeaderChipBounds(chip).getCentre()); };
    const auto plain = tip(Chip::Quantise);
    t.offer();
    EXPECT_TRUE(tip(Chip::Quantise).startsWith("Quantise to 1/8")) << tip(Chip::Quantise);
    EXPECT_TRUE(tip(Chip::QuantisePitches).startsWith("Fit notes to key: 2 notes are outside A Natural Minor"))
        << tip(Chip::QuantisePitches);
    EXPECT_TRUE(t.f.roll.getHeaderChipButtonForTest(Chip::Quantise)->getDescription().startsWith("Suggested. "));
    t.click(Chip::Quantise);
    EXPECT_EQ(tip(Chip::Quantise), plain);
    EXPECT_TRUE(t.f.roll.getHeaderChipButtonForTest(Chip::Quantise)->getDescription().isEmpty());
}

TEST(PianoRollFixes, NothingToFixIsSaidOnlyWhenTheUserAsked) {
    synth::melody::HumTake clean;
    clean.secondsPerBeat = 0.5;
    clean.lengthBeats = 8.0;
    for (int i = 0; i < 4; ++i)
        clean.notes.push_back({i * 0.5, i * 0.5 + 0.5, 57.0f + (i % 2 == 1 ? 3.0f : 0.0f), -20.0f});
    OfferFixture t(true, clean);
    t.offer();
    EXPECT_EQ(t.lit(), kNone);
    EXPECT_TRUE(t.fixes().noteText().isEmpty());
    t.fixes().offer({false, true, false});
    EXPECT_EQ(t.fixes().noteText(), "Nothing to fix in this clip");
}

TEST(PianoRollFixes, ANarrowHeaderKeepsTheLightOnItsMoreButton) {
    OfferFixture t;
    t.f.roll.setSize(300, 260);
    ASSERT_TRUE(t.f.roll.getHeaderChipBounds(Chip::Functions).isEmpty());
    EXPECT_FLOAT_EQ(t.f.roll.getMoreButton().suggestedForTest(), 0.0f);
    t.offer();
    EXPECT_FLOAT_EQ(t.f.roll.getMoreButton().suggestedForTest(), 1.0f);
    auto menu = t.f.roll.getMoreButton().buildMenu();
    bool found = false;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        found = found || it.getItem().text.startsWith("Functions..., suggested, ");
    EXPECT_TRUE(found);
}

// ---- Motion ----

TEST(PianoRollFixes, TheLightsFadeInTogetherOnceTheEditorIsOpenAndOutWhenUsed) {
    OfferFixture t;
    auto& lights = t.fixes().lights();
    lights.forceAnimateForTest(true);
    t.offer();
    lights.stepLightsForTest(150.0);
    EXPECT_FLOAT_EQ(t.fixes().litAmount(Chip::Quantise), 0.0f) << "the editor is still fading in";
    lights.stepLightsForTest(285.0);
    EXPECT_NEAR(t.fixes().litAmount(Chip::Quantise), 0.5f, 0.05f);
    EXPECT_FLOAT_EQ(t.fixes().litAmount(Chip::Quantise), t.fixes().litAmount(Chip::Functions));
    lights.stepLightsForTest(500.0);
    EXPECT_FLOAT_EQ(t.fixes().litAmount(Chip::Quantise), 1.0f);
    t.click(Chip::Quantise);
    EXPECT_FLOAT_EQ(t.fixes().litAmount(Chip::Quantise), 1.0f) << "it fades, it does not pop";
    lights.stepLightsForTest(110.0);
    EXPECT_NEAR(t.fixes().litAmount(Chip::Quantise), 0.5f, 0.05f);
    EXPECT_FLOAT_EQ(t.fixes().litAmount(Chip::Functions), 1.0f) << "the others hold still";
}

TEST(PianoRollFixes, TheDashesFadeInAndOut) {
    OfferFixture t;
    auto& lights = t.fixes().lights();
    lights.forceAnimateForTest(true);
    t.offer();
    t.point(Chip::QuantisePitches);
    const auto shown = [&] {
        float most = 0.0f;
        lights.forEachGhost([&](const auto&, float opacity) { most = std::max(most, opacity); });
        return most;
    };
    EXPECT_FLOAT_EQ(shown(), 0.0f);
    lights.stepGhostsForTest(60.0);
    EXPECT_NEAR(shown(), 0.5f, 0.05f);
    lights.stepGhostsForTest(200.0);
    EXPECT_FLOAT_EQ(shown(), 1.0f);
    t.pointAway();
    EXPECT_FLOAT_EQ(shown(), 1.0f);
    lights.stepGhostsForTest(60.0);
    EXPECT_NEAR(shown(), 0.5f, 0.05f);
}

TEST(PianoRollFixes, ReduceMotionShowsLightsAndDashesAtOnce) {
    synth::ui::setReducedMotionForTest(true);
    OfferFixture t;
    t.fixes().lights().forceAnimateForTest(true);
    t.offer();
    EXPECT_FLOAT_EQ(t.fixes().litAmount(Chip::Quantise), 1.0f);
    synth::ui::setReducedMotionForTest(std::nullopt);
}

TEST(PianoRollFixes, ALitButtonReadsInEveryTheme) {
    for (const auto& theme : {synth::theme::makeObsidian(), synth::theme::makeNeon(), synth::theme::makeWarm(),
                              synth::theme::makeDaylight()})
        for (const bool hovered : {false, true}) {
            juce::Image image(juce::Image::ARGB, 40, 20, true, juce::SoftwareImageType());
            juce::Graphics g(image);
            synth::theme::ChipState state;
            state.raised = true;
            state.hovered = hovered;
            const auto plain = synth::theme::paintChip(g, {0.0f, 0.0f, 40.0f, 20.0f}, theme, state);
            state.suggested = 1.0f;
            const auto fill = synth::theme::paintChip(g, {0.0f, 0.0f, 40.0f, 20.0f}, theme, state);
            EXPECT_NE(fill, plain) << theme.name;
            const auto ink = synth::ui::suggestedInk(theme, fill, fill.contrasting(0.9f), 1.0f);
            EXPECT_GE(synth::test::theme_sweep::contrastRatio(ink, fill), 4.5)
                << theme.name << (hovered ? " hovered" : "");
            EXPECT_GE(synth::test::theme_sweep::contrastRatio(theme.colors.accent, theme.colors.surface), 3.0)
                << theme.name << " dot";
        }
}
