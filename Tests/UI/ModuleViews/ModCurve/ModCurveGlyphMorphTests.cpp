// The small copies of a modulation curve morph instead of jumping (docs/layout/glyph-morph.md): the shared store keyed
// by the curve's identity, and the source scan that keeps every glyph painter on the store. The owners (the chip, a
// Macros knob's glyph, the chip on a cable) are held to every edit in ModCurveEntryPointTests.cpp.

#include "../../SourceScan.h"
#include "GlyphMorphTestHelpers.h"

using namespace glyph_morph_test;

// ---- The store ----

TEST(ModCurveGlyphMorph, AChangeIsDrawnInBetweenAt80MsAndLands) {
    GlyphClock clock;
    const GlyphKey key = 42;
    morph::observe(key, ModCurve::linear());
    morph::observe(key, preset("Exp"));
    EXPECT_TRUE(morph::isMorphing(key));
    expectMorph(
        clock, [key] { return morph::drawn(key); }, glyphLevels(ModCurve::linear()), glyphLevels(preset("Exp")),
        "store");
    EXPECT_FALSE(morph::isMorphing(key));
    EXPECT_FALSE(morph::needsFrame(key));
}

TEST(ModCurveGlyphMorph, TheClockStartsAtTheFirstPaintedFrame) {
    GlyphClock clock;
    const GlyphKey key = 7;
    morph::observe(key, ModCurve::linear());
    morph::observe(key, preset("Exp"));
    clock.t += 300.0; // an undo that stalled the message thread before its first paint
    expectMorph(
        clock, [key] { return morph::drawn(key); }, glyphLevels(ModCurve::linear()), glyphLevels(preset("Exp")),
        "after a stall");
}

TEST(ModCurveGlyphMorph, AChangeMidMorphStartsFromWhatIsDrawn) {
    GlyphClock clock;
    const GlyphKey key = 9;
    morph::observe(key, ModCurve::linear());
    morph::observe(key, preset("Exp"));
    (void)morph::drawn(key);
    clock.t += 60.0;
    const auto shown = morph::drawn(key);
    morph::observe(key, preset("S-curve"));
    EXPECT_TRUE(sameLevels(morph::drawn(key), shown, 1e-4f)) << "the second morph starts where the first one was";
    clock.t += 80.0;
    EXPECT_TRUE(strictlyBetween(morph::drawn(key), shown, glyphLevels(preset("S-curve"))));
}

TEST(ModCurveGlyphMorph, ALiveDragLandsAtOnceAndCutsAMorphShort) {
    GlyphClock clock;
    const GlyphKey key = 11;
    morph::observe(key, ModCurve::linear());
    morph::observe(key, preset("Exp"));
    (void)morph::drawn(key);
    clock.t += 40.0;
    morph::setLiveDrag(key, true);
    EXPECT_FALSE(morph::isMorphing(key)) << "the drag takes over the morph in flight";
    morph::observe(key, preset("S-curve"));
    EXPECT_TRUE(sameLevels(morph::drawn(key), glyphLevels(preset("S-curve"))));
    morph::setLiveDrag(key, false);
    morph::observe(key, preset("Log"));
    EXPECT_TRUE(morph::isMorphing(key)) << "after the drag, changes morph again";
}

TEST(ModCurveGlyphMorph, AnimationsOffAndReduceMotionLandAtOnce) {
    for (const bool off : {true, false}) {
        GlyphClock clock;
        const GlyphKey key = 13;
        morph::observe(key, ModCurve::linear());
        synth::ui::setAnimationMode(off ? synth::ui::AnimationMode::off : synth::ui::AnimationMode::reduced);
        morph::observe(key, preset("Exp"));
        EXPECT_FALSE(morph::isMorphing(key)) << (off ? "Off" : "Reduce Motion");
        EXPECT_TRUE(sameLevels(morph::drawn(key), glyphLevels(preset("Exp"))));
    }
}

TEST(ModCurveGlyphMorph, AnUnknownKeyLandsAndTheSameCurveChangesNothing) {
    GlyphClock clock;
    morph::observe(5, preset("Exp"));
    EXPECT_FALSE(morph::isMorphing(5));
    EXPECT_TRUE(sameLevels(morph::drawn(5), glyphLevels(preset("Exp"))));
    morph::observe(5, preset("Exp"));
    EXPECT_FALSE(morph::isMorphing(5));
}

// ---- The guard: every glyph goes through the store ----

// A modulation curve's glyph is painted only by ModCurveGlyphMorph.cpp (paintGlyphLevels), and only these owners call
// it, so each one morphs. A new place that shows a curve's glyph registers here and reads glyph_morph::drawn.
TEST(ModCurveGlyphMorph, EveryModCurveGlyphIsPaintedThroughTheMorphStore) {
    using namespace synth::test::source_scan;
    EXPECT_TRUE(countCallSites(std::regex(R"(\bpaintModCurveGlyph\b)"), "").empty())
        << "the old instant glyph painter is gone";
    const std::map<std::string, int> owners{
        {"Source/UI/ModuleViews/ModCurve/ModCurveGlyphMorph.h", 1},
        {"Source/UI/ModuleViews/ModCurve/ModCurveGlyphMorph.cpp", 1},
        {"Source/UI/ModuleViews/ModCurve/ModCurveChip.cpp", 1},
        {"Source/UI/Graph/CardBody/MacroCurveGlyph.cpp", 1},
        {"Source/UI/Graph/GraphEditor/GraphEditorCableCurveChips.cpp", 1},
    };
    expectCountsMatch("paintGlyphLevels", countCallSites(std::regex(R"(\bpaintGlyphLevels\s*\()"), ""), owners,
                      "EveryModCurveGlyphIsPaintedThroughTheMorphStore");
    std::map<std::string, int> uiTables;
    for (const auto& [file, n] : countCallSites(std::regex(R"(\brenderTable\s*\()"), ""))
        if (file.rfind("Source/UI/", 0) == 0)
            uiTables[file] = n;
    expectCountsMatch("renderTable", uiTables, {{"Source/UI/ModuleViews/ModCurve/ModCurveGlyphMorph.cpp", 1}},
                      "EveryModCurveGlyphIsPaintedThroughTheMorphStore (a curve's table in the UI is a glyph)");
}
