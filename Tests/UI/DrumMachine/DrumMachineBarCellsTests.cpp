// The drum machine on a clip that crosses a time-signature change: its cells start again at each bar line, and
// clicking, the keyboard, a drum's length, saving and the ideas all use those cells. Also how a bar line is drawn so
// that it stands out in the grid and its lanes.

#include "DrumMachineGrooveFixture.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumHitBlocks.h"
#include "UI/DrumMachine/DrumIdeas.h"
#include "UI/DrumMachine/DrumIdeasCounts.h"

using synth::ui::drumblocks::kGapPx;

namespace {

constexpr int kKick = 36;

// 4/4 for one bar, then 7/8, under an 11-beat clip (three whole bars).
struct BarCellsFixture : drumtest::GrooveFixture {
    synth::TransportService transport;

    BarCellsFixture() {
        grid.setTransport(&transport);
        doc.resizeClip(clip, 11.0);
        setSignature(7, 8);
        pick("1/8D");
        undo.clearUndoHistory();
    }
    void setSignature(int numerator, int denominator) {
        synth::TempoChangeList changes;
        if (numerator > 0)
            changes.put({1, 0.0, numerator, denominator});
        ASSERT_TRUE(transport.setTempoChanges(changes));
        grid.refreshFromDoc();
        grid.finishMotionsForTest();
    }
    void pick(const char* name) {
        grid.getStepsCombo().setCurrentName(name, juce::sendNotificationSync);
        grid.finishMotionsForTest();
    }
    int kickRow() { return grid.rowOfPitch(kKick); }
    void clickCell(int step) {
        const auto p = centreOf(grid.cellBounds(kickRow(), step));
        grid.mouseDown(leftClick(grid, p));
        grid.mouseUp(leftClick(grid, p));
    }
};

// 1/8D: 0, .75, 1.5, 2.25, 3, 3.75 | 4, 4.75, 5.5, 6.25, 7 | 7.5, 8.25, 9, 9.75, 10.5
constexpr double kStarts[] = {0, 0.75, 1.5, 2.25, 3.0, 3.75, 4.0, 4.75, 5.5, 6.25, 7.0, 7.5, 8.25, 9.0, 9.75, 10.5};

} // namespace

TEST(DrumMachineBarCellsTest, CellsAreDrawnFromEachBarLineAndAClickLandsThere) {
    BarCellsFixture f;
    ASSERT_EQ(f.grid.getStepCount(), 16);
    // A cell that starts on a bar line stands 2 px further in than the rest.
    for (int step = 0; step < 16; ++step) {
        const bool onBarLine = step == 6 || step == 11;
        EXPECT_NEAR(f.grid.cellBounds(f.kickRow(), step).getX(),
                    f.grid.beatToX(kStarts[step]) + (onBarLine ? 3.0 : 2.0), 0.75)
            << step;
    }
    EXPECT_LT(f.grid.cellBounds(f.kickRow(), 5).getWidth(), f.grid.cellBounds(f.kickRow(), 4).getWidth());

    for (const int step : {5, 6, 11})
        f.clickCell(step);
    ASSERT_EQ(f.c().notes.size(), 3u);
    EXPECT_NEAR(f.c().notes[0].startBeat, 3.75, 1e-9);
    EXPECT_NEAR(f.c().notes[0].lengthBeats, 0.25, 1e-9) << "a short cell's hit ends at the bar line";
    EXPECT_NEAR(f.c().notes[1].startBeat, 4.0, 1e-9);
    EXPECT_NEAR(f.c().notes[1].lengthBeats, 0.75, 1e-9);
    EXPECT_NEAR(f.c().notes[2].startBeat, 7.5, 1e-9);

    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(f.doc.toVar()));
    DrumMachineComponent reopened;
    reopened.setTransport(&f.transport);
    reopened.setTimelineDoc(&loaded);
    reopened.setSize(1000, 360);
    reopened.openClip(f.clip);
    for (int step = 0; step < 16; ++step)
        EXPECT_EQ(reopened.getCellVelocity(reopened.rowOfPitch(kKick), step) > 0, step == 5 || step == 6 || step == 11)
            << step;
}

TEST(DrumMachineBarCellsTest, ArrowKeysWalkEveryCellShortOnesIncluded) {
    BarCellsFixture f;
    f.grid.keyPressed(juce::KeyPress(juce::KeyPress::homeKey));
    for (int step = 0; step < 16; ++step) {
        EXPECT_TRUE(f.grid.getAccessibilityValueText().contains("step " + juce::String(step + 1) + ",")) << step;
        f.grid.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    }
}

TEST(DrumMachineBarCellsTest, ChangingTheSignatureMovesTheCellsOfTheOpenClipAndKeepsItsHits) {
    BarCellsFixture f;
    f.clickCell(6);
    f.setSignature(0, 0);
    EXPECT_EQ(f.grid.getStepCount(), 15) << "one signature: cells of one length again";
    EXPECT_NEAR(f.grid.cellBounds(f.kickRow(), 6).getX(), f.grid.beatToX(4.5) + 2.0, 1.0);
    EXPECT_NEAR(f.c().notes[0].startBeat, 4.0, 1e-9);
    EXPECT_GT(f.grid.getCellVelocity(f.kickRow(), 5), 0) << "beat 4 is inside the sixth cell now";
    f.setSignature(7, 8);
    EXPECT_GT(f.grid.getCellVelocity(f.kickRow(), 6), 0);
}

// One frame of the old hits on the new cells showed as a jump before the glide.
TEST(DrumMachineBarCellsTest, ASignatureChangeRefreshesTheGridBeforeTheNextPaintAndOnlyOnce) {
    BarCellsFixture f;
    f.clickCell(7); // 4.75
    f.transport.onTimeSignatureChanged = [&f] { f.grid.followTimeSignature(); };
    ASSERT_TRUE(f.transport.setTempoChanges({}));
    EXPECT_GT(f.grid.getCellVelocity(f.kickRow(), 6), 0) << "the hit is in the cell that now holds beat 4.75";
    EXPECT_EQ(f.grid.getCellVelocity(f.kickRow(), 7), 0);

    f.doc.addNote(f.clip, makeNote(0.0, kKick, 0.25));
    f.grid.followTimeSignature();
    EXPECT_EQ(f.grid.getCellVelocity(f.kickRow(), 0), 0) << "the tempo map did not change again: nothing to follow";
}

TEST(DrumMachineBarCellsTest, ADrumsRepeatsShowTheCellsThatPlay) {
    BarCellsFixture f;
    f.clickCell(0);
    f.grid.setRowLength(kKick, 4);
    f.grid.finishMotionsForTest();
    EXPECT_EQ(f.grid.getRowLength(kKick), 4);
    std::vector<double> shown;
    for (int step = 0; step < 16; ++step)
        if (step == 0 || f.grid.ghostSourceStep(f.kickRow(), step) == 0)
            shown.push_back(kStarts[step]);
    const auto snapshot = synth::TimelineSnapshot::buildFrom(f.doc, 4.0, {}, &f.transport.getTempoMap());
    ASSERT_EQ(snapshot->notes.size(), shown.size());
    for (size_t i = 0; i < shown.size(); ++i)
        EXPECT_NEAR(snapshot->notes[i].startBeat, shown[i], 1e-9);

    // The same length seen on another grid still repeats at the beats that play.
    f.pick("1/16");
    for (const double beat : shown) {
        const int cell = f.grid.cellGrid().cellOf(beat);
        if (beat > 0.0)
            EXPECT_EQ(f.grid.ghostSourceStep(f.kickRow(), cell), 0) << beat;
    }
}

TEST(DrumMachineBarCellsTest, StartersFillsAndRandomPatternsFollowTheBars) {
    using namespace synth::ui::drumideas;
    BarCellsFixture f;
    f.pick("1/16");
    const Grid grid{11.0, 4.0, 0.25, f.grid.cellGrid()};
    std::vector<double> kicks;
    for (const auto& note : starter(Style::House, grid))
        if (note.pitch == kKick)
            kicks.push_back(note.startBeat);
    EXPECT_EQ(kicks, (std::vector<double>{0, 1, 2, 3, 4, 5, 6, 7, 7.5, 8.5, 9.5, 10.5}));

    const auto roll = addFill({}, grid, Fill::SnareRoll, false);
    ASSERT_EQ(roll.size(), 4u);
    EXPECT_NEAR(roll.front().startBeat, 10.0, 1e-9) << "the last beat of the last bar";

    const auto random = randomize({}, grid, 1.0, false, 7);
    for (const double bar : {0.0, 4.0, 7.5})
        EXPECT_TRUE(std::any_of(random.notes.begin(), random.notes.end(), [bar](const auto& note) {
            return note.pitch == kKick && std::abs(note.startBeat - bar) < 1e-9;
        })) << bar;
    EXPECT_EQ(diffHits({}, roll, f.grid.cellGrid()).added, 4);
}

TEST(DrumMachineBarCellsTest, CopiesLandOnTheCellUnderThePointerAndRepeatFromTheBarLine) {
    BarCellsFixture f;
    f.clickCell(5); // 3.75, the short cell
    f.grid.setFocusCell({f.kickRow(), 5});
    ASSERT_TRUE(f.grid.duplicateSelection());
    ASSERT_EQ(f.c().notes.size(), 2u);
    EXPECT_NEAR(f.c().notes[1].startBeat, 4.0, 1e-9)
        << "the short cell ends at the bar line, so its repeat starts there";
    f.undo.undo();
    f.grid.refreshFromDoc();

    const auto from = centreOf(f.grid.cellBounds(f.kickRow(), 5)), to = centreOf(f.grid.cellBounds(f.kickRow(), 11));
    const int alt = juce::ModifierKeys::altModifier;
    f.grid.mouseDown(leftClick(f.grid, from, alt));
    f.grid.mouseDrag(leftDrag(f.grid, to, from, alt));
    f.grid.mouseUp(leftDrag(f.grid, to, from, alt));
    ASSERT_EQ(f.c().notes.size(), 2u);
    EXPECT_NEAR(f.c().notes[1].startBeat, 7.5, 1e-9);
    EXPECT_TRUE(f.grid.isCellSelected(f.kickRow(), 11));

    f.setSignature(0, 0);
    EXPECT_EQ(f.grid.getSelectedCellCount(), 0) << "its steps were cells of the old bars";
}

//==============================================================================
namespace {

// Two 4/4 bars, so one bar line at beat 4.
struct BarLineFixture : drumtest::GrooveFixture {
    synth::TransportService transport;

    BarLineFixture() {
        grid.setTransport(&transport);
        doc.resizeClip(clip, 8.0);
        grid.refreshFromDoc();
        pick("1/16");
    }
    void pick(const char* name) {
        grid.getStepsCombo().setCurrentName(name, juce::sendNotificationSync);
        grid.finishMotionsForTest();
    }
    void add(double beat) {
        doc.addNote(clip, makeNote(beat, kKick, 0.25));
        grid.refreshFromDoc();
        grid.finishMotionsForTest();
    }
    int row() { return grid.rowOfPitch(kKick); }
    float gap(int left, int right) {
        return static_cast<float>(grid.cellBounds(row(), right).getX() - grid.cellBounds(row(), left).getRight());
    }
    int lineX() { return static_cast<int>(std::lround(grid.beatToX(4.0))); } // the line fills [x, x + 1)
    float blockGap(int step) {
        const auto blocks = grid.drawnBlocksForTest(row(), step);
        EXPECT_EQ(blocks.size(), 2u);
        return blocks.size() < 2 ? -1.0f : blocks[1].shape.getX() - blocks[0].shape.getRight();
    }
};

} // namespace

TEST(DrumMachineBarLineTest, CellsEitherSideOfABarLineStandTwoPixelsClearOfIt) {
    BarLineFixture f;
    EXPECT_EQ(f.grid.barLineBeats(), (std::vector<double>{4.0}));
    EXPECT_FLOAT_EQ(f.gap(14, 15), 4.0f);
    EXPECT_FLOAT_EQ(f.gap(16, 17), 4.0f);
    EXPECT_EQ(f.lineX() - f.grid.cellBounds(f.row(), 15).getRight(), 2);
    EXPECT_EQ(f.grid.cellBounds(f.row(), 16).getX() - (f.lineX() + 1), 2);
}

TEST(DrumMachineBarLineTest, TwoHitsOfOneCellArePulledApartAtTheBarLine) {
    BarLineFixture f;
    f.add(3.75);
    f.add(4.0);
    f.add(6.0);
    f.add(6.25);
    f.pick("1/8D"); // cells of 0.75 beat: 3.75 to 4.5 crosses the line
    ASSERT_EQ(f.grid.getStepCount(), 11);
    EXPECT_NEAR(f.blockGap(5), 5.0f, 0.01f);
    const auto blocks = f.grid.drawnBlocksForTest(f.row(), 5);
    const float line = static_cast<float>(std::lround(f.grid.beatToX(4.0)));
    EXPECT_NEAR(blocks[0].shape.getRight(), line - 2.0f, 0.5f) << "the gap stands on the line";
    EXPECT_NEAR(blocks[1].shape.getX(), line + 3.0f, 0.5f);
    EXPECT_NEAR(f.blockGap(8), kGapPx, 0.01f) << "two hits of the same bar keep the thin gap";
    const auto cell = f.grid.cellBounds(f.row(), 5);
    EXPECT_NEAR(cell.getX(), f.grid.beatToX(3.75) + 2.0, 1.0) << "a crossing cell does not move";
    EXPECT_EQ(f.c().notes.size(), 4u);
    EXPECT_NEAR(f.c().notes[1].startBeat, 4.0, 1e-9);
}

TEST(DrumMachineBarLineTest, TheLoudnessLanesBarsStandWithTheCellsAndAClickAtTheLineStillLands) {
    BarLineFixture f;
    f.add(3.75);
    f.add(4.0);
    f.grid.getRowLabels().getNameButton(kKick)->onClick();
    f.grid.setLaneShown(synth::ui::DrumLaneKind::Loudness, true);
    f.grid.finishMotionsForTest();
    auto& lane = f.grid.getLane(synth::ui::DrumLaneKind::Loudness);
    ASSERT_EQ(lane.getHits().size(), 2u);
    EXPECT_EQ(lane.barBounds(0).getRight(), f.grid.cellBounds(f.row(), 15).getRight());
    EXPECT_EQ(lane.barBounds(1).getX(), f.grid.cellBounds(f.row(), 16).getX());

    // Just left of the line, outside the drawn bar, is still the first hit's column.
    const juce::Point<float> press{static_cast<float>(std::floor(f.grid.beatToX(4.0))) - 2.0f,
                                   static_cast<float>(lane.getHeight()) * 0.5f};
    ASSERT_GE(press.x, static_cast<float>(lane.barBounds(0).getRight()));
    lane.mouseDown(leftClick(lane, press));
    EXPECT_EQ(lane.getFocusedHit(), 0);
    EXPECT_NE(lane.valueOf(0), 100);
    EXPECT_EQ(lane.valueOf(1), 100);
    lane.mouseUp(leftClick(lane, press));
}

TEST(DrumMachineBarLineTest, LinesFollowTheClipsPlaceAndTheMeter) {
    BarLineFixture f;
    f.doc.moveClip(f.clip, 2.0); // starts in the middle of a bar
    f.grid.refreshFromDoc();
    EXPECT_EQ(f.grid.barLineBeats(), (std::vector<double>{2.0, 6.0}));
    f.doc.moveClip(f.clip, 0.0);
    synth::TempoChangeList changes;
    changes.put({1, 0.0, 7, 8});
    ASSERT_TRUE(f.transport.setTempoChanges(changes));
    f.grid.refreshFromDoc();
    EXPECT_EQ(f.grid.barLineBeats(), (std::vector<double>{4.0, 7.5}));
}

TEST(DrumMachineBarLineTest, NarrowCellsAndBlocksKeepTheirWidthWhenZoomedFarOut) {
    BarLineFixture f;
    f.add(3.75);
    f.add(4.0);
    f.pick("1/64");
    f.grid.setHorizontalView(20.0, 0.0);
    for (int step = 0; step < f.grid.getStepCount(); ++step)
        EXPECT_GE(f.grid.cellBounds(f.row(), step).getWidth(), 1) << step;
    f.pick("1/8D");
    for (const auto& block : f.grid.drawnBlocksForTest(f.row(), 5))
        EXPECT_GE(block.shape.getWidth(), 1.0f);
}
