// The piano roll's controller lanes: picking a lane, drawing a curve in the strip with the real mouse handlers, one
// undo step per gesture, the keys, and switching back to velocity.

#include "../Layout/PointEditing/DoubleClickSequence.h"
#include "PianoRollVelocityTestHelpers.h"
#include "Timeline/ControllerLanes.h"

#include "UI/Timeline/AutomationLaneEditor.h"
#include <cmath>

using synth::ui::AutomationLaneEditor;
using synth::ui::PianoRollControllerLane;

namespace {

struct ControllerLaneFixture : VelocityLaneFixture {
    Bed bed = makeBed({100});

    PianoRollControllerLane& controller() { return *lane().controllerLane(); }
    AutomationLaneEditor& curve() { return controller().curveEditor(); }

    // A point in the curve's coordinates for `beat` and a controller value (5 px hit radius, 8 px padding).
    juce::Point<float> at(double beat, double value) {
        const float x = (float)(roll.beatToX(beat) - curve().getX() - lane().getX());
        const float pad = 8.0f;
        return {x, pad + (float)(1.0 - value / 127.0) * ((float)curve().getHeight() - 2.0f * pad)};
    }

    void drag(juce::Point<float> from, juce::Point<float> to) {
        curve().mouseDown(leftClick(curve(), from));
        for (int i = 1; i <= 8; ++i)
            curve().mouseDrag(leftDrag(curve(), from + (to - from) * ((float)i / 8.0f), from));
        curve().mouseUp(leftDrag(curve(), to, from));
    }

    const synth::CcLane* clipLane(int cc = 1) const { return synth::findCcLane(doc.getClip(bed.clipId)->ccLanes, cc); }
};

} // namespace

TEST(PianoRollControllerLaneTest, TheStripShowsVelocityUntilAControllerIsPicked) {
    ControllerLaneFixture f;
    EXPECT_EQ(f.controller().shownController(), PianoRollControllerLane::kVelocity);
    EXPECT_FALSE(f.curve().isVisible());
    EXPECT_EQ(f.controller().selector().getButtonText(), "Vel");

    f.controller().showController(1);
    EXPECT_TRUE(f.curve().isVisible());
    EXPECT_EQ(f.controller().selector().getButtonText(), "Mod");
    EXPECT_EQ(f.curve().getX(), (int)f.roll.beatToX(0.0)) << "the curve's beat 0 is the grid's";

    f.controller().showController(PianoRollControllerLane::kVelocity);
    EXPECT_FALSE(f.curve().isVisible());
}

TEST(PianoRollControllerLaneTest, TheMenuOffersVelocityModWheelExpressionAndOtherNumbers) {
    ControllerLaneFixture f;
    ASSERT_TRUE(f.doc.setClipControllerLane(f.bed.clipId, 74, {{0.0, 5.0}}));
    EXPECT_EQ(f.controller().offeredControllers(), (std::vector<int>{1, 11, 74}));
    f.controller().applyMenuResult(74 + 1);
    EXPECT_EQ(f.controller().shownController(), 74);
    EXPECT_EQ(f.controller().selector().getButtonText(), "C74") << "short enough not to be cut to another number";
    f.controller().showController(11);
    EXPECT_EQ(f.controller().selector().getButtonText(), "Exp");
    f.controller().showController(74);
    f.controller().applyMenuResult(0);
    EXPECT_EQ(f.controller().shownController(), 74) << "a dismissed menu changes nothing";
}

TEST(PianoRollControllerLaneTest, DrawingARampIsOneUndoStepAndUndoTakesItBack) {
    ControllerLaneFixture f;
    f.controller().showController(1);
    f.roll.setActiveTool(synth::ui::EditTool::Draw);
    f.drag(f.at(1.0, 0), f.at(3.0, 127));

    const auto* lane = f.clipLane();
    ASSERT_NE(lane, nullptr);
    ASSERT_GE(lane->points.size(), 2u);
    EXPECT_NEAR(lane->points.front().beat, 1.0, 0.3);
    EXPECT_LT(lane->points.front().value, 20.0);
    EXPECT_GT(lane->points.back().value, 110.0);

    ASSERT_TRUE(f.undo.canUndo());
    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_EQ(f.clipLane(), nullptr);
    EXPECT_FALSE(f.undo.canUndo()) << "one gesture, one undo step";
    f.undo.redo();
    f.roll.refreshFromDoc();
    ASSERT_NE(f.clipLane(), nullptr);
}

TEST(PianoRollControllerLaneTest, ADoubleClickAddsAPointAndTheEraserRemovesIt) {
    ControllerLaneFixture f;
    f.controller().showController(11);
    synth::ui::test::sendDoubleClick(f.curve(), f.at(2.0, 64));
    const auto* lane = f.clipLane(11);
    ASSERT_NE(lane, nullptr);
    ASSERT_EQ(lane->points.size(), 1u);
    EXPECT_NEAR(lane->points[0].beat, 2.0, 1e-6);
    EXPECT_NEAR(lane->points[0].value, 64.0, 3.0);

    f.roll.setActiveTool(synth::ui::EditTool::Erase);
    f.drag(f.at(1.8, 64), f.at(2.2, 64));
    EXPECT_EQ(f.clipLane(11), nullptr);
}

TEST(PianoRollControllerLaneTest, DeleteInTheCurveNeverDeletesNotes) {
    ControllerLaneFixture f;
    f.controller().showController(1);
    f.roll.getSelectionForTest().setSelection({f.bed.notes[0]});
    f.curve().keyPressed(juce::KeyPress(juce::KeyPress::deleteKey));
    EXPECT_NE(f.doc.getNote(f.bed.notes[0]), nullptr);
}

TEST(PianoRollControllerLaneTest, AnotherClipShowsItsOwnCurve) {
    ControllerLaneFixture f;
    ASSERT_TRUE(f.doc.setClipControllerLane(f.bed.clipId, 1, {{1.0, 90.0}}));
    const auto trackId = f.doc.getTracks().front().id;
    const auto second = f.doc.addClip(trackId, 8.0, 8.0, "Second");
    f.controller().showController(1);
    f.open(second);
    synth::ui::test::sendDoubleClick(f.curve(), f.at(10.0, 30));
    ASSERT_NE(synth::findCcLane(f.doc.getClip(second)->ccLanes, 1), nullptr);
    EXPECT_NEAR(synth::findCcLane(f.doc.getClip(second)->ccLanes, 1)->points.front().beat, 2.0, 1e-6)
        << "stored from the clip's start";
    EXPECT_EQ(f.clipLane()->points.size(), 1u) << "the first clip's curve is untouched";
}

TEST(PianoRollControllerLaneTest, TheNextLaneKeyOpensTheStripAndCycles) {
    ControllerLaneFixture f;
    f.roll.setVelocityLaneVisible(false);
#if JUCE_MAC
    const juce::KeyPress key('v', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0);
#else
    const juce::KeyPress key(
        'v', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier,
        0);
#endif
    EXPECT_TRUE(f.roll.keyPressed(key));
    EXPECT_TRUE(f.roll.isVelocityLaneVisible());
    EXPECT_EQ(f.controller().shownController(), 1);
    f.roll.keyPressed(key);
    EXPECT_EQ(f.controller().shownController(), 11);
    f.roll.keyPressed(key);
    EXPECT_EQ(f.controller().shownController(), PianoRollControllerLane::kVelocity);
}

TEST(PianoRollControllerLaneTest, DraggingAnExistingPointIsOneUndoStep) {
    ControllerLaneFixture f;
    ASSERT_TRUE(f.doc.setClipControllerLane(f.bed.clipId, 1, {{1.0, 20.0}, {3.0, 100.0}}));
    f.controller().showController(1);
    f.drag(f.at(3.0, 100), f.at(3.0, 40));

    ASSERT_NE(f.clipLane(), nullptr);
    ASSERT_EQ(f.clipLane()->points.size(), 2u);
    EXPECT_NEAR(f.clipLane()->points[1].value, 40.0, 3.0);
    ASSERT_TRUE(f.undo.canUndo());
    f.undo.undo();
    f.roll.refreshFromDoc();
    ASSERT_NE(f.clipLane(), nullptr);
    EXPECT_NEAR(f.clipLane()->points[1].value, 100.0, 1e-9);
    EXPECT_FALSE(f.undo.canUndo()) << "one drag, one undo step";
}

// Regression guard: the empty lane's flat line sets one point at the clip's start, in one undo step.
TEST(PianoRollControllerLaneTest, DraggingTheFlatLineOfAnEmptyLaneSetsItsLevelInOneStep) {
    ControllerLaneFixture f;
    f.controller().showController(11); // rests at 127, along the top
    f.drag(f.at(3.0, 127), f.at(3.0, 40));

    const auto* lane = f.clipLane(11);
    ASSERT_NE(lane, nullptr);
    ASSERT_EQ(lane->points.size(), 1u);
    EXPECT_NEAR(lane->points[0].beat, 0.0, 1e-9);
    EXPECT_NEAR(lane->points[0].value, 40.0, 3.0);
    ASSERT_TRUE(f.undo.canUndo());
    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_EQ(f.clipLane(11), nullptr);
    EXPECT_FALSE(f.undo.canUndo());
}

// The real dispatch path: with a curve shown a press in the strip lands on the curve, not on the velocity sticks.
TEST(PianoRollControllerLaneTest, APressInTheStripReachesTheCurveAndTheGutterChipStaysClickable) {
    ControllerLaneFixture f;
    f.roll.setVisible(true);
    f.controller().showController(1);
    EXPECT_EQ(f.roll.getComponentAt(f.lane().getBounds().getCentre()), &f.curve());
    const auto chip = f.roll.getLocalArea(&f.controller().selector(), f.controller().selector().getLocalBounds());
    EXPECT_EQ(f.roll.getComponentAt(chip.getCentre()), &f.controller().selector());
}
