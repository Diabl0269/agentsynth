// The drum machine on a clip that crosses a time-signature change: its cells start again at each bar line, and
// clicking, the keyboard, a drum's length, saving and the ideas all use those cells.

#include "DrumMachineGrooveFixture.h"
#include "Timeline/TimelineSnapshot.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumIdeas.h"
#include "UI/DrumMachine/DrumIdeasCounts.h"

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
    for (int step = 0; step < 16; ++step)
        EXPECT_NEAR(f.grid.cellBounds(f.kickRow(), step).getX(), f.grid.beatToX(kStarts[step]) + 2.0, 1.0) << step;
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
