// A hit in the drum grid and its bars in the lanes are one value: a drag of either shows on both before release, what
// was shown is what the release writes (one undo step), Escape restores both, and the hit's tooltip says its loudness.

#include "DrumMachineGrooveFixture.h"
#include "UI/DrumMachine/DrumCellMarks.h"

using drumtest::GrooveFixture;
using drumtest::inLane;

namespace {

constexpr int kKick = 36;
constexpr int kSnare = 38;

juce::KeyPress key(int code, int mods = 0) { return juce::KeyPress(code, juce::ModifierKeys(mods), 0); }

int kickRow(GrooveFixture& f) { return f.grid.rowOfPitch(kKick); }

// Everything the grid shows about a cell's hit: its loudness and its marks.
juce::String shownCell(GrooveFixture& f, int row, int step) {
    const auto marks = f.grid.getCellMarks(row, step);
    return juce::String(f.grid.getCellVelocity(row, step)) + " " + juce::String((int)marks.dimmed) + " " +
           juce::String(marks.repeatTicks) + " " + juce::String((int)marks.flam) + " " + marks.condition + " " +
           juce::String(marks.playOffset, 2);
}

juce::Point<float> cellCentre(GrooveFixture& f, int row, int step) { return centreOf(f.grid.cellBounds(row, step)); }

struct LaneDrag {
    juce::Point<float> from, to;
};

LaneDrag dragBar(DrumHitLane& lane, float fraction) {
    const LaneDrag d{inLane(lane, 0, 0.5f), inLane(lane, 0, fraction)};
    lane.mouseDown(leftClick(lane, d.from));
    lane.mouseDrag(leftDrag(lane, d.to, d.from));
    return d;
}

juce::Point<float> dragHit(GrooveFixture& f, int row, int step, float dy) {
    const auto start = cellCentre(f, row, step);
    f.grid.mouseDown(leftClick(f.grid, start));
    f.grid.mouseDrag(leftDrag(f.grid, start + juce::Point<float>(0.0f, dy), start));
    return start;
}

void releaseHit(GrooveFixture& f, juce::Point<float> start, float dy) {
    f.grid.mouseUp(leftDrag(f.grid, start + juce::Point<float>(0.0f, dy), start));
}

void expectOneUndoStepBackTo(GrooveFixture& f, int velocity) {
    f.undo.undo();
    f.grid.refreshFromDoc();
    EXPECT_EQ(f.velocities(kKick).front(), velocity);
    EXPECT_FALSE(f.undo.canUndo()) << "one undo step for the whole drag";
}

} // namespace

TEST(DrumMachineLinkTest, ALaneDragShowsOnTheGridBeforeReleaseInEveryLane) {
    for (int i = 0; i < synth::ui::kDrumLaneKindCount; ++i) {
        const auto kind = static_cast<DrumLaneKind>(i);
        SCOPED_TRACE(synth::ui::drumLaneSpec(kind).name.toStdString());
        GrooveFixture f(800);
        f.addHits(kKick, {0, 4});
        f.showLane(kind);
        auto& lane = f.grid.getLane(kind);
        const auto before = shownCell(f, kickRow(f), 0);
        const auto untouched = shownCell(f, kickRow(f), 4);

        const auto drag = dragBar(lane, kind == DrumLaneKind::Loudness || kind == DrumLaneKind::Chance ? 0.2f : 0.9f);
        const auto midDrag = shownCell(f, kickRow(f), 0);
        EXPECT_NE(midDrag, before) << "the hit follows the bar";
        EXPECT_EQ(shownCell(f, kickRow(f), 4), untouched);
        EXPECT_FALSE(f.undo.canUndo()) << "nothing is written while the drag is live";

        lane.mouseUp(leftDrag(lane, drag.to, drag.from));
        EXPECT_EQ(shownCell(f, kickRow(f), 0), midDrag) << "the release writes what the drag showed";
        f.undo.undo();
        f.grid.refreshFromDoc();
        EXPECT_EQ(shownCell(f, kickRow(f), 0), before);
        EXPECT_FALSE(f.undo.canUndo());
    }
}

TEST(DrumMachineLinkTest, EscapeInALaneDragRestoresTheHitAndTheBar) {
    GrooveFixture f(800);
    f.addHits(kKick, {0});
    f.showLoudness();
    auto& lane = f.grid.getLane(DrumLaneKind::Loudness);
    dragBar(lane, 0.2f);
    ASSERT_LT(f.grid.getCellVelocity(kickRow(f), 0), 100);
    EXPECT_TRUE(lane.keyPressed(key(juce::KeyPress::escapeKey)));
    EXPECT_EQ(f.grid.getCellVelocity(kickRow(f), 0), 100);
    EXPECT_EQ(lane.valueOf(0), 100);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineLinkTest, AHitDragMovesItsBarAndReleaseCommitsWhatBothShowed) {
    GrooveFixture f(800);
    f.addHits(kKick, {0, 4});
    f.showLoudness();
    auto& lane = f.grid.getLane(DrumLaneKind::Loudness);
    const int barBefore = lane.drawnBarBounds(0).getHeight();

    const auto start = dragHit(f, kickRow(f), 0, 30.0f); // down is quieter
    const int shown = f.grid.getCellVelocity(kickRow(f), 0);
    ASSERT_LT(shown, 100);
    EXPECT_EQ(lane.valueOf(0), shown) << "the bar follows the hit";
    EXPECT_EQ(lane.valueOf(1), 100);
    const auto barMidDrag = lane.drawnBarBounds(0);
    EXPECT_LT(barMidDrag.getHeight(), barBefore);
    EXPECT_EQ(f.velocities(kKick).front(), 100) << "nothing is written while the drag is live";

    releaseHit(f, start, 30.0f);
    EXPECT_EQ(f.velocities(kKick).front(), shown);
    EXPECT_EQ(lane.valueOf(0), shown);
    EXPECT_EQ(lane.drawnBarBounds(0), barMidDrag);
    expectOneUndoStepBackTo(f, 100);
    EXPECT_EQ(lane.valueOf(0), 100);
}

TEST(DrumMachineLinkTest, EscapeInAHitDragRestoresTheHitAndTheBar) {
    GrooveFixture f(800);
    f.addHits(kKick, {0});
    f.showLoudness();
    auto& lane = f.grid.getLane(DrumLaneKind::Loudness);
    dragHit(f, kickRow(f), 0, 30.0f);
    ASSERT_LT(lane.valueOf(0), 100);
    EXPECT_TRUE(f.grid.keyPressed(key(juce::KeyPress::escapeKey)));
    EXPECT_EQ(f.grid.getCellVelocity(kickRow(f), 0), 100);
    EXPECT_EQ(lane.valueOf(0), 100);
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineLinkTest, ADragOnAnUnpickedRowLeavesThePickedRowsBarsAlone) {
    GrooveFixture f(800);
    f.addHits(kKick, {0});
    f.addHits(kSnare, {0});
    f.showLoudness();
    dragHit(f, f.grid.rowOfPitch(kSnare), 0, 30.0f);
    EXPECT_EQ(f.grid.getLane(DrumLaneKind::Loudness).valueOf(0), 100);
    EXPECT_EQ(f.grid.getSelectedPitch(), kKick);
}

TEST(DrumMachineLinkTest, TheRepeatsPastADrumsEndFollowALaneDrag) {
    GrooveFixture f(800);
    f.addHits(kKick, {0});
    f.grid.setRowLength(kKick, 4);
    f.showLoudness();
    auto& lane = f.grid.getLane(DrumLaneKind::Loudness);
    dragBar(lane, 0.2f);
    f.grid.setFocusCell({kickRow(f), 4});
    const auto shown = "loudness " + juce::String(f.grid.getCellVelocity(kickRow(f), 0));
    EXPECT_NE(shown, "loudness 100");
    EXPECT_TRUE(f.grid.getAccessibilityValueText().contains(shown)) << f.grid.getAccessibilityValueText();
}

TEST(DrumMachineLinkTest, AHitDragDuringAnUndoGlideFollowsThePointerWithNoEasing) {
    drumtest::AnimationModeGuard fullMotion(synth::ui::AnimationMode::full);
    GrooveFixture f(800);
    f.addHits(kKick, {0});
    f.grid.setFocusCell({kickRow(f), 0});
    f.grid.keyPressed(key(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier));
    f.grid.forceVelocityGlideForTest(true);
    f.undo.undo();
    f.grid.refreshFromDoc();
    ASSERT_TRUE(f.grid.isVelocityGlideActive());
    dragHit(f, kickRow(f), 0, 30.0f);
    EXPECT_EQ(f.grid.drawnVelocityForTest(kickRow(f), 0), (float)f.grid.getCellVelocity(kickRow(f), 0));
}

TEST(DrumMachineLinkTest, ShiftUpAndDownOnAHitMoveItsBar) {
    GrooveFixture f(800);
    f.addHits(kKick, {0});
    f.showLoudness();
    f.grid.setFocusCell({kickRow(f), 0});
    f.grid.keyPressed(key(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier));
    EXPECT_EQ(f.grid.getLane(DrumLaneKind::Loudness).valueOf(0), 90);
    f.grid.keyPressed(key(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier));
    EXPECT_EQ(f.grid.getLane(DrumLaneKind::Loudness).valueOf(0), 100);
}

TEST(DrumMachineLinkTest, AHitsTooltipSaysItsLoudnessAndThatADragChangesIt) {
    GrooveFixture f(800);
    f.addHits(kKick, {0}, 80);
    f.grid.mouseMove(hover(f.grid, cellCentre(f, kickRow(f), 0)));
    EXPECT_TRUE(f.grid.getTooltip().startsWith("Loudness 80. Drag up or down to change it")) << f.grid.getTooltip();
    f.grid.mouseMove(hover(f.grid, cellCentre(f, kickRow(f), 1)));
    EXPECT_EQ(f.grid.getTooltip(), f.grid.SettableTooltipClient::getTooltip()) << "an empty cell";
}

// The lane is short enough to leave the rows room and tall enough for a bar and its number.
TEST(DrumMachineLinkTest, ALaneIsShortByDefault) { EXPECT_EQ(DrumMachineComponent::kLaneHeight, 48); }
