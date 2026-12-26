// ModMatrixSourcesTests.cpp
//
// The Mod Matrix's source list offers the jacks a module's card draws, not its raw channels: an
// LFO (one CV jack, two silent pass-through channels behind it) is one entry. A routing saved from a
// channel the list no longer offers still shows its source instead of a blank box. A routing row that is added or
// removed (Add Modulation, undo, redo) grows in or shrinks away through the shared ExitEnterListMotion
// (ModMatrixRowMotion.cpp); Tools/ui-verify/scenarios/mod-matrix-edits-no-pop.yaml runs it on screen.

#include "../Layout/ExitEnterList/OneMovement.h"
#include "ModMatrixCanvasHelpers.h"

#include "Modules/PolyMidiModule.h"
#include "UI/Graph/ModMatrixEndpoints.h"
#include "UI/Graph/ModMatrixPicker.h"
#include "UI/Layout/ExitEnterList/ExitEnterListMotion.h"
#include "UI/Layout/ReducedMotion.h"
#include <gtest/gtest.h>

namespace {

using synth::ui::ModMatrixPicker;

std::unique_ptr<ModMatrixPicker> openSourcePicker(MatrixCanvas& c) {
    std::unique_ptr<juce::Component> captured;
    c.matrix().setPickerLauncherForTest(
        [&captured](std::unique_ptr<juce::Component> p, juce::Rectangle<int>) { captured = std::move(p); });
    c.matrix().getRowSourceComboForTest(0)->showPopup();
    return std::unique_ptr<ModMatrixPicker>(dynamic_cast<ModMatrixPicker*>(captured.release()));
}

struct RowMotionRig {
    MatrixCanvas c{Boxed::DestInside};
    synth::ui::AnimationMode savedMode = synth::ui::animationMode();
    RowMotionRig() {
        c.matrix().setRowMotionForcedForTest(true);
        c.matrix().setVisible(true);
        c.matrix().resized();
    }
    ~RowMotionRig() { synth::ui::setAnimationMode(savedMode); }
    synth::ui::ExitEnterListMotion* motion() { return c.matrix().getRowMotionForTest(); }
    bool running() { return motion() != nullptr && motion()->isRunning(); }
    static juce::String keyOf(NodeID id) { return juce::String(id.uid); }
    void update() { c.matrix().updateRowsFromGraph(); } // what the 10 Hz tick does
    void finish() {
        if (motion() != nullptr)
            motion()->finishNow();
    }
};

} // namespace

TEST(ModMatrixSources, AnLfoOffersItsOneCvJack) {
    LFOModule lfo;
    ASSERT_EQ(lfo.getTotalNumOutputChannels(), 8) << "seven pass-through channels sit behind the CV jack";

    const auto outputs = synth::ui::modSourceOutputs(lfo);
    ASSERT_EQ(outputs.size(), 1u);
    EXPECT_EQ(outputs.front().channel, 0);
    EXPECT_TRUE(outputs.front().label.isEmpty()) << "a single entry reads as just the module's name";
}

TEST(ModMatrixSources, AJackFrontingTwoPolyHeadsListsEachByRole) {
    PolyMidiModule poly;
    const auto outputs = synth::ui::modSourceOutputs(poly);
    ASSERT_EQ(outputs.size(), 2u);
    EXPECT_EQ(outputs[0].label, "Poly Out Pitch");
    EXPECT_EQ(outputs[1].label, "Poly Out Gate");
    EXPECT_NE(outputs[0].channel, outputs[1].channel);
}

TEST(ModMatrixSources, EveryEntryIsADrawnJack) {
    OscillatorModule osc;
    const auto outputs = synth::ui::modSourceOutputs(osc);
    ASSERT_FALSE(outputs.empty());
    EXPECT_LE((int)outputs.size(), osc.getVisibleOutputPortCount() * 2);
    EXPECT_LT((int)outputs.size(), osc.getTotalNumOutputChannels()) << "not one per raw channel";
}

TEST(ModMatrixSources, ThePickerListsTheLfoOnce) {
    MatrixCanvas c{Boxed::DestInside};
    c.addRow();
    c.editor.setModuleDisplayName(c.lfo, "Wobble");
    c.matrix().updateRowsFromGraph();
    auto picker = openSourcePicker(c);
    ASSERT_NE(picker, nullptr);

    picker->setSearchTextForTest("wobble");
    const auto items = picker->getVisibleItemTextsForTest();
    ASSERT_EQ(items.size(), 1u);
    EXPECT_EQ(items.front(), "Wobble");
}

TEST(ModMatrixSources, ARoutingFromAnUnlistedChannelKeepsItsSourceVisible) {
    MatrixCanvas c{Boxed::DestInside};
    c.engine.addModRouting(c.lfo, 1, c.filterOut, kCutoff); // an LFO pass-through, as an old project may hold
    c.matrix().updateRowsFromGraph();
    c.matrix().updateRowsFromGraph();

    ASSERT_EQ(c.matrix().getNumRowsForTest(), 1);
    EXPECT_TRUE(c.matrix().getRowSourceComboTextForTest(0).endsWith("Out 2"))
        << "was: " << c.matrix().getRowSourceComboTextForTest(0);

    c.matrix().updateRowsFromGraph(); // the next tick does not add it twice
    auto picker = openSourcePicker(c);
    ASSERT_NE(picker, nullptr);
    picker->setSearchTextForTest("out 2");
    EXPECT_EQ(picker->getVisibleItemTextsForTest().size(), 1u);
}

TEST(ModMatrixRowMotion, AnAddedRowGrowsInInsteadOfLandingInOneFrame) {
    RowMotionRig r;
    r.c.addRow();
    ASSERT_EQ(r.c.matrix().getNumRowsForTest(), 1);
    ASSERT_TRUE(r.running()) << "the new row grows in";
    EXPECT_EQ(r.motion()->enterGhostCount(), 0) << "at the first frame it has no height yet";
    r.motion()->applyAtMs(r.motion()->timeline().totalMs() * 0.7);
    EXPECT_EQ(r.motion()->enterGhostCount(), 1) << "part way, it is drawn";
    r.motion()->applyAtMs(r.motion()->timeline().totalMs());
}

TEST(ModMatrixRowMotion, UndoShrinksTheRowAwayAndRedoGrowsItBack) {
    RowMotionRig r;
    r.c.addRow();
    r.finish();
    ASSERT_TRUE(r.c.undo.undo());
    r.c.matrix().updateRowsFromGraph();
    ASSERT_EQ(r.c.matrix().getNumRowsForTest(), 0);
    ASSERT_TRUE(r.running()) << "the undone row shrinks away";
    EXPECT_EQ(r.motion()->exitGhostCount(), 1);
    r.finish();

    ASSERT_TRUE(r.c.undo.redo());
    r.c.matrix().updateRowsFromGraph();
    ASSERT_EQ(r.c.matrix().getNumRowsForTest(), 1);
    EXPECT_TRUE(r.running()) << "the redone row grows back";
}

TEST(ModMatrixRowMotion, AnimationsOffLandsAtOnce) {
    RowMotionRig r;
    synth::ui::setAnimationMode(synth::ui::AnimationMode::off);
    r.c.addRow();
    EXPECT_FALSE(r.running());
    ASSERT_TRUE(r.c.undo.undo());
    r.c.matrix().updateRowsFromGraph();
    EXPECT_FALSE(r.running());
}

TEST(ModMatrixRowMotion, ReduceMotionPlaysTheSharedReducedMotion) {
    RowMotionRig r;
    synth::ui::setReducedMotionForTest(true);
    r.c.addRow();
    synth::ui::setReducedMotionForTest(std::nullopt);
    ASSERT_TRUE(r.running());
    EXPECT_TRUE(r.motion()->isReducedMotion());
}

// A row the user added and the space it takes are one movement, forwards, on undo and on redo.
TEST(ModMatrixRowMotion, AnAddedRowGrowsWithItsSpaceAndSoDoItsUndoAndRedo) {
    synth::ui::setReducedMotionForTest(false);
    RowMotionRig r;
    const auto id = r.c.addRow();
    ASSERT_TRUE(r.running());
    synth::test::expectRowMovesWithItsSpace(*r.motion(), r.keyOf(id), false);
    r.finish();

    ASSERT_TRUE(r.c.undo.undo());
    r.update();
    ASSERT_TRUE(r.running());
    synth::test::expectRowMovesWithItsSpace(*r.motion(), r.keyOf(id), true);
    r.finish();

    ASSERT_TRUE(r.c.undo.redo());
    r.update();
    ASSERT_TRUE(r.running());
    synth::test::expectRowMovesWithItsSpace(*r.motion(), r.keyOf(id), false);
    synth::ui::setReducedMotionForTest(std::nullopt);
}

// An undo the matrix has not looked at yet does not turn the next Add into a restore.
TEST(ModMatrixRowMotion, AnAddRightAfterAnUnrelatedUndoStillGrowsWithItsSpace) {
    synth::ui::setReducedMotionForTest(false);
    RowMotionRig r;
    auto& graph = r.c.engine.getGraph();
    r.c.undo.recordStructuralChange(graph, [&] { graph.removeNode(r.c.spare); });
    ASSERT_TRUE(r.c.undo.undo());
    const auto id = r.c.addRow();
    ASSERT_TRUE(r.running());
    synth::test::expectRowMovesWithItsSpace(*r.motion(), r.keyOf(id), false);
    synth::ui::setReducedMotionForTest(std::nullopt);
}

TEST(ModMatrixRowMotion, DeletingARowStillShrinksThenClosesAndItsUndoMakesRoomFirst) {
    synth::ui::setReducedMotionForTest(false);
    RowMotionRig r;
    const auto id = r.c.addRow();
    r.finish();
    auto& graph = r.c.engine.getGraph();
    r.c.undo.recordStructuralChange(graph, [&] { graph.removeNode(id); });
    r.update();
    ASSERT_TRUE(r.running());
    EXPECT_FALSE(r.motion()->timeline().together);
    EXPECT_TRUE(r.motion()->timeline().hasExit);
    r.finish();

    ASSERT_TRUE(r.c.undo.undo());
    r.update();
    ASSERT_TRUE(r.running());
    EXPECT_FALSE(r.motion()->timeline().together);
    EXPECT_TRUE(r.motion()->timeline().hasEnter);
    synth::ui::setReducedMotionForTest(std::nullopt);
}
