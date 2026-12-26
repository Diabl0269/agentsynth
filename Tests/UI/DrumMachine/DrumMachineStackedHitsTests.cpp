// A coarser grid keeps every note at its beat, so a cell can hold several. Each is its own block, placed where it plays
// and as tall as it is loud; every edit of the cell moves them together; the step change itself writes nothing.

#include "DrumMachineGrooveFixture.h"
#include "UI/DrumMachine/DrumHitBlocks.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/ThemeManager.h"
#include "UI/Timeline/TrackColour.h"

using drumtest::AnimationModeGuard;
using drumtest::inLane;
namespace drumblocks = synth::ui::drumblocks;
namespace drumgrid = synth::ui::drumgrid;

namespace {

constexpr int kKick = 36;

struct Hit {
    double beat;
    int velocity;
};

struct StackedFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    DrumMachineComponent grid;
    synth::TrackId track;
    ClipId clip;

    // Kick notes on a one-bar clip (4 beats) shown at `steps` per bar.
    StackedFixture(int steps, const std::vector<Hit>& hits) {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        track = doc.addTrack(TrackKind::Midi, "Drums");
        clip = doc.addClip(track, 0.0, 4.0, "Beat 1");
        EXPECT_TRUE(doc.setClipStepsPerBar(clip, steps));
        for (const auto& hit : hits) {
            auto note = makeNote(hit.beat, kKick, 0.125);
            note.velocity = hit.velocity;
            doc.addNote(clip, note);
        }
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 380);
        grid.openClip(clip);
        grid.setSelectedPitch(kKick);
        undo.clearUndoHistory();
    }
    ~StackedFixture() { grid.setLookAndFeel(nullptr); }

    const synth::Clip& c() { return *doc.getClip(clip); }
    int row() { return grid.rowOfPitch(kKick); }
    std::vector<int> velocities() {
        std::vector<int> out;
        for (const auto& note : c().notes)
            out.push_back(note.velocity);
        return out;
    }
    void setSteps(int steps) {
        ASSERT_TRUE(doc.setClipStepsPerBar(clip, steps));
        grid.refreshFromDoc();
        grid.finishMotionsForTest();
    }
    // The step change as the Grid menu writes it: one undo step.
    void editSteps(int steps) {
        undo.recordTimelineChange(doc, [&] { doc.setClipStepsPerBar(clip, steps); });
        grid.refreshFromDoc();
    }
    void undoOnce() {
        ASSERT_TRUE(undo.undo());
        grid.refreshFromDoc();
    }
    DrumHitLane& loudness() {
        auto& lane = grid.getLane(DrumLaneKind::Loudness);
        if (!grid.isLaneShown(DrumLaneKind::Loudness)) {
            grid.setLaneShown(DrumLaneKind::Loudness, true);
            grid.finishMotionsForTest();
        }
        return lane;
    }
    // The lane sits in the scrolling window, so its own bounds are not the grid's: where it is in a render().
    juce::Rectangle<int> loudnessArea() {
        auto& lane = loudness();
        return grid.getLocalArea(&lane, lane.getLocalBounds());
    }
    juce::Point<float> centre(int step) { return centreOf(grid.cellBounds(row(), step)); }
    void press(int code, int mods = 0) { grid.keyPressed(juce::KeyPress(code, juce::ModifierKeys(mods), 0)); }
    juce::Image render() {
        juce::Image image(juce::Image::ARGB, grid.getWidth(), grid.getHeight(), true, juce::SoftwareImageType());
        juce::Graphics g(image);
        grid.paintEntireComponent(g, false);
        return image;
    }
};

std::vector<Hit> evenRow(int count, double spacing, int loud = 100, int quiet = 60) {
    std::vector<Hit> hits;
    for (int i = 0; i < count; ++i)
        hits.push_back({spacing * i, i % 2 == 0 ? loud : quiet});
    return hits;
}

drumgrid::CellHits cellOf(const std::vector<Hit>& startsAndLoudness) {
    drumgrid::CellHits hits;
    std::int64_t id = 1;
    for (const auto& hit : startsAndLoudness) {
        hits.ids.push_back(synth::NoteId{id});
        hits.blocks.push_back({synth::NoteId{id++}, hit.beat, hit.velocity});
        hits.velocity = std::max(hits.velocity, hit.velocity);
    }
    return hits;
}

using Velocities = std::vector<int>;

} // namespace

//==============================================================================
// Where the blocks stand

// Regression test for FRO1671: a coarser grid stacked notes in a cell with nothing to say so.
TEST(DrumMachineStackedHitsTest, AFullRowAtThirtyTwoShowsTwoBlocksPerCellAtSixteenAndTheSameNotesBackAtThirtyTwo) {
    StackedFixture f(32, evenRow(32, 0.125));
    const auto original = f.c().notes;
    ASSERT_EQ(original.size(), 32u);
    EXPECT_EQ(f.grid.getStackedHitCount(f.row(), 0), 0);
    f.setSteps(16);
    for (int step = 0; step < 16; ++step) {
        EXPECT_EQ(f.grid.getStackedHitCount(f.row(), step), 2) << step;
        const auto cell = f.grid.cellBounds(f.row(), step).toFloat();
        const auto blocks = f.grid.drawnBlocksForTest(f.row(), step);
        ASSERT_EQ(blocks.size(), 2u);
        EXPECT_EQ(blocks[0].velocity, 100);
        EXPECT_EQ(blocks[1].velocity, 60);
        EXPECT_FLOAT_EQ(blocks[0].shape.getX(), cell.getX());
        EXPECT_NEAR(blocks[1].shape.getX(), cell.getCentreX(), 0.51f) << "the second hit starts half way";
        EXPECT_FLOAT_EQ(blocks[1].shape.getX() - blocks[0].shape.getRight(), 1.0f) << "one pixel between them";
        EXPECT_FLOAT_EQ(blocks[1].shape.getRight(), cell.getRight());
    }
    f.setSteps(32);
    EXPECT_EQ(f.grid.getStackedHitCount(f.row(), 0), 0);
    ASSERT_EQ(f.c().notes.size(), original.size());
    for (size_t i = 0; i < original.size(); ++i) {
        EXPECT_EQ(f.c().notes[i].id, original[i].id);
        EXPECT_EQ(f.c().notes[i].startBeat, original[i].startBeat);
        EXPECT_EQ(f.c().notes[i].lengthBeats, original[i].lengthBeats);
        EXPECT_EQ(f.c().notes[i].velocity, original[i].velocity);
    }
}

TEST(DrumMachineStackedHitsTest, TripletAndOffGridHitsStandAtTheirTrueStarts) {
    StackedFixture f(8, {{0.0, 100}, {0.5 / 3.0, 80}, {1.0 / 3.0, 60}, {0.5, 100}, {0.9, 70}, {1.2, 90}});
    const auto startsAt = [&](int step, size_t index) {
        const auto cell = f.grid.cellBounds(f.row(), step).toFloat();
        const auto blocks = f.grid.drawnBlocksForTest(f.row(), step);
        return index < blocks.size() ? (blocks[index].shape.getX() - cell.getX()) / cell.getWidth() : -1.0f;
    };
    EXPECT_NEAR(startsAt(0, 0), 0.0f, 0.01f);
    EXPECT_NEAR(startsAt(0, 1), 1.0f / 3.0f, 0.01f);
    EXPECT_NEAR(startsAt(0, 2), 2.0f / 3.0f, 0.01f);
    EXPECT_NEAR(startsAt(1, 1), 0.8f, 0.01f);
    EXPECT_NEAR(startsAt(2, 0), 0.4f, 0.01f) << "a single late hit starts where it plays too";
}

TEST(DrumMachineStackedHitsTest, ANudgeOrSwingMovesTheTickNotTheBlock) {
    StackedFixture f(16, evenRow(2, 0.125));
    const auto still = f.grid.drawnBlocksForTest(f.row(), 0);
    EXPECT_TRUE(f.grid.getCellMarks(f.row(), 0).playTicks.empty());
    ASSERT_TRUE(f.doc.setNoteNudge(f.c().notes[1].id, 0.2));
    f.grid.refreshFromDoc();
    const auto nudged = f.grid.drawnBlocksForTest(f.row(), 0);
    ASSERT_EQ(nudged.size(), 2u);
    EXPECT_EQ(nudged[1].shape, still[1].shape);
    const auto ticks = f.grid.getCellMarks(f.row(), 0).playTicks;
    ASSERT_EQ(ticks.size(), 1u) << "only the nudged hit plays off its start";
    EXPECT_GT(ticks[0], 0.5);
}

TEST(DrumMachineStackedHitsTest, ALoneHitAtTheStartFillsItsCellAsBefore) {
    const auto blocks = drumblocks::layOut(cellOf({{0.0, 1}}), 10.0f, 40.0f, 4.0f);
    ASSERT_EQ(blocks.size(), 1u);
    EXPECT_EQ(blocks[0].shape, juce::Rectangle<float>(10.0f, 4.0f, 40.0f, 0.0f));
    EXPECT_FLOAT_EQ(drumblocks::heightOf(20.0f / 127.0f, 1.0f, 20.0f, 0.0f), 1.0f);
}

TEST(DrumMachineStackedHitsTest, GapsCloseBelowThreePixelsAndNoHitIsLost) {
    const auto two = cellOf({{0.0, 100}, {0.5, 60}});
    const auto wide = drumblocks::layOut(two, 0.0f, 8.0f, 4.0f);
    EXPECT_FLOAT_EQ(wide[1].shape.getX() - wide[0].shape.getRight(), 1.0f);
    const auto narrow = drumblocks::layOut(two, 0.0f, 4.0f, 4.0f);
    EXPECT_FLOAT_EQ(narrow[1].shape.getX(), narrow[0].shape.getRight()) << "blocks under 3 px touch";
    EXPECT_GT(narrow[1].shape.getWidth(), 0.0f);

    const auto sliver = drumblocks::layOut(cellOf({{0.0, 40}, {0.5, 90}}), 0.0f, 1.0f, 0.0f);
    EXPECT_FLOAT_EQ(sliver[0].shape.getWidth(), 0.0f);
    EXPECT_FLOAT_EQ(sliver[1].shape.getWidth(), 1.0f) << "one pixel of cell shows the loudest";
    const auto together = drumblocks::layOut(cellOf({{0.0, 40}, {0.0, 90}}), 0.0f, 40.0f, 4.0f);
    EXPECT_FLOAT_EQ(together[0].shape.getWidth(), 0.0f);
    EXPECT_FLOAT_EQ(together[1].shape.getWidth(), 40.0f) << "two hits at once show the loudest";
}

TEST(DrumMachineStackedHitsTest, ARepeatIsItsOwnBlockCutFromTheTopAndJoinedAtTheFoot) {
    auto hits = cellOf({{0.0, 100}, {0.5, 100}});
    hits.blocks[1].repeat = 2;
    hits.blocks[1].repeatCells = 0.5;
    const auto blocks = drumblocks::layOut(hits, 0.0f, 80.0f, 4.0f);
    EXPECT_TRUE(blocks[0].cuts.empty()) << "only the repeated hit is cut";
    ASSERT_EQ(blocks[1].cuts.size(), 1u);
    EXPECT_NEAR(blocks[1].cuts[0], 0.5f, 0.02f);
    const auto path = drumblocks::outline(blocks[1], blocks[1].shape, 0.0f, 20.0f);
    const float slit = blocks[1].shape.getX() + blocks[1].shape.getWidth() * blocks[1].cuts[0] - 0.5f;
    EXPECT_FALSE(path.contains(slit, 3.0f));
    EXPECT_TRUE(path.contains(slit, 18.0f));
    EXPECT_TRUE(path.contains(slit + 5.0f, 3.0f));
}

//==============================================================================
// What is painted

// Each block, the quiet one too, reads against the cell (and its bar against the lane) in every theme, at its own
// height, with the cell showing between the two.
TEST(DrumMachineStackedHitsTest, EveryBlockReadsAgainstTheCellAndTheLaneInEveryTheme) {
    synth::theme::ThemeManager themes;
    synth::theme::AppLookAndFeel lf;
    for (const auto& theme : themes.getThemes()) {
        SCOPED_TRACE(theme.id.toStdString());
        lf.applyTheme(theme);
        StackedFixture f(16, {{0.0, 110}, {0.125, 6}});
        f.grid.setLookAndFeel(&lf);
        f.loudness();
        f.grid.setSelectedPitch(kKick);
        f.grid.finishMotionsForTest();
        const auto lane = f.loudnessArea();
        const auto image = f.render();
        const auto blocks = f.grid.drawnBlocksForTest(f.row(), 0);
        ASSERT_EQ(blocks.size(), 2u);
        const auto cell = f.grid.cellBounds(f.row(), 0);
        const int quietX = juce::roundToInt(blocks[1].shape.getCentreX());
        const int loudX = juce::roundToInt(blocks[0].shape.getCentreX());
        const int gapX = juce::roundToInt(blocks[1].shape.getX()) - 1;
        // The strongest contrast with the empty cell in the bottom three pixels of a column.
        const auto best = [&](int x, int bottom, juce::Colour behind) {
            float contrast = 1.0f;
            for (int y = bottom - 3; y < bottom; ++y)
                contrast = std::max(contrast, synth::ui::colourContrast(image.getPixelAt(x, y), behind));
            return contrast;
        };
        const auto empty = image.getPixelAt(quietX, cell.getY() + 3);
        EXPECT_GE(best(quietX, cell.getBottom(), empty), 3.0f) << "the quiet hit";
        EXPECT_GE(best(loudX, cell.getBottom(), empty), 3.0f) << "the loud hit";
        EXPECT_NE(image.getPixelAt(loudX, cell.getCentreY()), empty) << "the loud one is tall";
        EXPECT_EQ(image.getPixelAt(quietX, cell.getCentreY()), empty) << "the quiet one is low";
        EXPECT_EQ(image.getPixelAt(gapX, cell.getCentreY()), empty) << "the cell shows in the gap";

        const int laneBottom = lane.getBottom() - DrumHitLane::kBarInsetPx;
        const auto laneEmpty = image.getPixelAt(quietX, lane.getY() + 4);
        EXPECT_GE(best(quietX, laneBottom, laneEmpty), 3.0f) << "the quiet bar part";
        EXPECT_GE(best(loudX, laneBottom, laneEmpty), 3.0f) << "the loud bar part";
        EXPECT_EQ(image.getPixelAt(quietX, lane.getCentreY()), laneEmpty);
        EXPECT_EQ(image.getPixelAt(gapX, laneBottom - 2), laneEmpty) << "the bar is split where the blocks are";
    }
}

//==============================================================================
// Edits move every hit of the cell

TEST(DrumMachineStackedHitsTest, ADragMovesBothHitsAndStopsWhenTheQuietOneReachesOne) {
    StackedFixture f(16, evenRow(2, 0.125));
    const auto start = f.centre(0);
    const auto to = start + juce::Point<float>(0.0f, 20.0f);
    f.grid.mouseDown(leftClick(f.grid, start));
    f.grid.mouseDrag(leftDrag(f.grid, to, start));
    const int shown = f.grid.getCellVelocity(f.row(), 0);
    ASSERT_LT(shown, 100);
    f.grid.mouseUp(leftDrag(f.grid, to, start));
    EXPECT_EQ(f.velocities(), (Velocities{shown, shown - 40}));
    f.undoOnce();
    EXPECT_EQ(f.velocities(), (Velocities{100, 60}));
    EXPECT_FALSE(f.undo.canUndo()) << "one undo step";

    const auto far = start + juce::Point<float>(0.0f, 900.0f);
    f.grid.mouseDown(leftClick(f.grid, start));
    f.grid.mouseDrag(leftDrag(f.grid, far, start));
    EXPECT_EQ(f.grid.getCellVelocity(f.row(), 0), 41) << "the preview stops where the release will";
    f.grid.mouseUp(leftDrag(f.grid, far, start));
    EXPECT_EQ(f.velocities(), (Velocities{41, 1}));
}

TEST(DrumMachineStackedHitsTest, ShiftUpAndDownMoveBothHitsAndStopAtTheEnds) {
    StackedFixture f(16, evenRow(2, 0.125));
    f.grid.setFocusCell({f.row(), 0});
    f.press(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier);
    const auto once = f.velocities();
    EXPECT_GT(once[0], 100);
    EXPECT_EQ(once[0] - once[1], 40);
    f.undoOnce();
    EXPECT_EQ(f.velocities(), (Velocities{100, 60})) << "one undo step";
    for (int i = 0; i < 20; ++i)
        f.press(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier);
    EXPECT_EQ(f.velocities(), (Velocities{127, 87}));
    for (int i = 0; i < 30; ++i)
        f.press(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
    EXPECT_EQ(f.velocities(), (Velocities{41, 1}));
}

TEST(DrumMachineStackedHitsTest, AKeyThatCannotMoveTheCellLeavesNothingToUndo) {
    StackedFixture f(16, {{0.0, 127}, {0.125, 60}});
    f.grid.setFocusCell({f.row(), 0});
    f.press(juce::KeyPress::upKey, juce::ModifierKeys::commandModifier);
    EXPECT_EQ(f.velocities(), (Velocities{127, 60}));
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineStackedHitsTest, TheLoudnessLaneMovesBothHitsByDragAndByKey) {
    StackedFixture f(16, evenRow(2, 0.125));
    auto& lane = f.loudness();
    ASSERT_EQ(lane.getHits().size(), 1u);
    const auto from = inLane(lane, 0, 0.7f), to = inLane(lane, 0, 0.6f), floor = inLane(lane, 0, 0.0f);
    lane.mouseDown(leftClick(lane, from));
    lane.mouseDrag(leftDrag(lane, to, from));
    const int shown = lane.valueOf(0);
    EXPECT_EQ(f.grid.getCellVelocity(f.row(), 0), shown) << "the grid follows the bar";
    lane.mouseUp(leftDrag(lane, to, from));
    EXPECT_EQ(f.velocities(), (Velocities{shown, shown - 40}));
    f.undoOnce();
    EXPECT_EQ(f.velocities(), (Velocities{100, 60})) << "one undo step";

    lane.mouseDown(leftClick(lane, from));
    lane.mouseDrag(leftDrag(lane, floor, from));
    EXPECT_EQ(lane.valueOf(0), 41) << "the bar stops where the release will";
    lane.mouseUp(leftDrag(lane, floor, from));
    EXPECT_EQ(f.velocities(), (Velocities{41, 1}));
    lane.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    EXPECT_EQ(f.velocities(), (Velocities{41, 1}));
    lane.keyPressed(juce::KeyPress(juce::KeyPress::upKey));
    const auto raised = f.velocities();
    EXPECT_GT(raised[1], 1);
    EXPECT_EQ(raised[0] - raised[1], 40);
}

TEST(DrumMachineStackedHitsTest, AnAccentLiftsTheCellAndASecondOneBringsTheSameHitsBack) {
    StackedFixture f(16, evenRow(2, 0.125));
    f.grid.setFocusCell({f.row(), 0});
    f.press(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier);
    EXPECT_EQ(f.velocities(), (Velocities{127, 87}));
    EXPECT_FLOAT_EQ(f.grid.accentTickForTest(f.row(), 0), 1.0f);
    f.press(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier);
    EXPECT_EQ(f.velocities(), (Velocities{100, 60}));
    f.undoOnce();
    f.undoOnce();
    EXPECT_FALSE(f.undo.canUndo()) << "one undo step each";
}

// The clamp's one limit: the quiet hit reaches 1 before the loudest is below the accent, and both stop there.
TEST(DrumMachineStackedHitsTest, AnAccentOffStopsWhenTheQuietHitReachesOne) {
    StackedFixture f(16, {{0.0, 127}, {0.125, 3}});
    f.grid.setFocusCell({f.row(), 0});
    f.press(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier);
    EXPECT_EQ(f.velocities(), (Velocities{125, 1}));
}

TEST(DrumMachineStackedHitsTest, AClickOrBackspaceRemovesEveryHitInOneUndoStep) {
    StackedFixture f(16, evenRow(4, 0.125));
    f.grid.setFocusCell({f.row(), 0});
    f.press(juce::KeyPress::backspaceKey);
    EXPECT_EQ(f.c().notes.size(), 2u);
    f.undoOnce();
    EXPECT_EQ(f.velocities(), (Velocities{100, 60, 100, 60}));
    EXPECT_FALSE(f.undo.canUndo());
    f.grid.mouseDown(leftClick(f.grid, f.centre(1)));
    f.grid.mouseUp(leftClick(f.grid, f.centre(1)));
    EXPECT_EQ(f.c().notes.size(), 2u);
    f.undoOnce();
    EXPECT_EQ(f.c().notes.size(), 4u);
    EXPECT_FALSE(f.undo.canUndo());
}

//==============================================================================
// Words

TEST(DrumMachineStackedHitsTest, TheTooltipAndTheScreenReaderSayHowManyHitsAndHowLoud) {
    StackedFixture f(32, evenRow(32, 0.125));
    f.setSteps(16);
    f.grid.mouseMove(hover(f.grid, f.centre(4)));
    EXPECT_TRUE(f.grid.getTooltip().startsWith("2 hits here, loudness 100 and 60. Drag")) << f.grid.getTooltip();
    f.grid.setFocusCell({f.row(), 4});
    EXPECT_EQ(f.grid.getAccessibilityValueText(), "Kick, step 5, 2 hits, loudness 100 and 60");
    auto& lane = f.loudness();
    lane.setFocusedHit(4);
    EXPECT_EQ(lane.getAccessibilityValueText(), "Kick, step 5, 2 hits, loudness 100 and 60");
    f.setSteps(8);
    f.grid.setFocusCell({f.row(), 0});
    EXPECT_EQ(f.grid.getAccessibilityValueText(), "Kick, step 1, 4 hits, loudness 100, 60, 100 and 60");
    f.setSteps(32);
    f.grid.mouseMove(hover(f.grid, f.centre(4)));
    EXPECT_TRUE(f.grid.getTooltip().startsWith("Loudness 100. Drag")) << f.grid.getTooltip();
    f.grid.setFocusCell({f.row(), 4});
    EXPECT_EQ(f.grid.getAccessibilityValueText(), "Kick, step 5, hit, loudness 100");
}

//==============================================================================
// Motion

namespace {

struct GlidingFixture : StackedFixture {
    explicit GlidingFixture(synth::ui::AnimationMode mode = synth::ui::AnimationMode::full)
        : StackedFixture(32, evenRow(32, 0.125))
        , animations(mode) {
        grid.forceBlockGlideForTest(true);
        grid.forceVelocityGlideForTest(true);
        loudness().forceGlideForTest(true);
    }
    AnimationModeGuard animations;
};

} // namespace

TEST(DrumMachineStackedHitsTest, OnAStepChangeTheBlocksSlideFromWhereTheyAreAndUndoPlaysItBack) {
    GlidingFixture f;
    const auto fine = f.grid.drawnBlocksForTest(f.row(), 1).at(0).shape; // the second hit, in its own cell
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    f.editSteps(16);
    EXPECT_TRUE(f.grid.isBlockGlideActive());
    EXPECT_EQ(f.grid.getLeavingHitCount(), 0) << "no hit shrinks out: they are all still here";
    EXPECT_FALSE(f.grid.isHitMotionActive(f.row(), 0)) << "and none grows in";
    const auto second = [&] { return f.grid.drawnBlocksForTest(f.row(), 0).at(1).shape; };
    EXPECT_NEAR(second().getX(), fine.getX(), 0.01f) << "the first frame is the old picture";
    EXPECT_NEAR(second().getWidth(), fine.getWidth(), 0.01f);
    f.grid.stepBlockGlideForTest(40.0);
    const auto mid = second();
    f.grid.stepBlockGlideForTest(1000.0);
    const auto coarse = second();
    EXPECT_FALSE(f.grid.isBlockGlideActive());
    EXPECT_LT(mid.getX(), fine.getX());
    EXPECT_GT(mid.getX(), coarse.getX());

    f.undoOnce();
    const auto back = [&] { return f.grid.drawnBlocksForTest(f.row(), 1).at(0).shape; };
    EXPECT_NEAR(back().getX(), coarse.getX(), 0.01f) << "undo starts from the coarse picture";
    f.grid.stepBlockGlideForTest(1000.0);
    EXPECT_EQ(back(), fine);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

// A frame painted at the start of the slide is the old grid's picture, and the last one the new grid's.
TEST(DrumMachineStackedHitsTest, AStepChangePaintsNoPop) {
    GlidingFixture f;
    const auto differing = [](const juce::Image& a, const juce::Image& b, juce::Rectangle<int> area) {
        int count = 0;
        for (int y = area.getY(); y < area.getBottom(); ++y)
            for (int x = area.getX(); x < area.getRight(); ++x) {
                const auto p = a.getPixelAt(x, y), q = b.getPixelAt(x, y);
                count += std::abs(p.getRed() - q.getRed()) + std::abs(p.getGreen() - q.getGreen()) +
                                     std::abs(p.getBlue() - q.getBlue()) >
                                 24
                             ? 1
                             : 0;
            }
        return count;
    };
    const auto row = f.grid.cellBounds(f.row(), 0).getUnion(f.grid.cellBounds(f.row(), 31));
    const auto before = f.render();
    f.editSteps(16);
    const auto start = f.render();
    f.grid.stepBlockGlideForTest(1000.0);
    const auto after = f.render();
    EXPECT_EQ(differing(before, start, row), 0);
    EXPECT_GT(differing(before, after, row), 100);
}

TEST(DrumMachineStackedHitsTest, ReduceMotionFadesTheBlocksInTheirNewPlaces) {
    GlidingFixture f(synth::ui::AnimationMode::reduced);
    f.editSteps(16);
    const auto cell = f.grid.cellBounds(f.row(), 0).toFloat();
    EXPECT_NEAR(f.grid.drawnBlocksForTest(f.row(), 0).at(1).shape.getX(), cell.getCentreX(), 0.51f) << "no slide";
    EXPECT_LT(f.loudness().barAlpha(0), 1.0f) << "a fade instead, in the lane too";
}

TEST(DrumMachineStackedHitsTest, WithAnimationsOffTheStepChangeLandsAtOnce) {
    GlidingFixture f(synth::ui::AnimationMode::off);
    f.editSteps(16);
    EXPECT_FALSE(f.grid.isBlockGlideActive());
    EXPECT_FLOAT_EQ(f.loudness().barAlpha(0), 1.0f);
}

TEST(DrumMachineStackedHitsTest, AnUndoneEditGlidesEveryBlockAndItsBarPartTogether) {
    GlidingFixture f;
    f.setSteps(16);
    f.grid.setFocusCell({f.row(), 0});
    for (int i = 0; i < 2; ++i)
        f.press(juce::KeyPress::downKey, juce::ModifierKeys::commandModifier);
    const auto lowered = f.velocities();
    EXPECT_FALSE(f.grid.isVelocityGlideActive()) << "a live edit lands at once";
    f.undoOnce();
    auto& lane = f.loudness();
    EXPECT_NEAR(f.grid.drawnVelocityForTest(f.row(), 0), static_cast<float>(lowered[0]), 0.5f);
    EXPECT_TRUE(lane.isGliding());
    const int resting = lane.barBounds(0).getHeight();
    f.grid.stepVelocityGlideForTest(40.0);
    lane.stepGlideForTest(40.0);
    const float mid = f.grid.drawnVelocityForTest(f.row(), 0);
    EXPECT_GT(mid, static_cast<float>(lowered[0]));
    EXPECT_LT(mid, static_cast<float>(f.velocities()[0]));
    EXPECT_LT(lane.drawnBarBounds(0).getHeight(), resting);
    // Both blocks are lower than at rest on the same frame.
    const auto moving = f.render();
    f.grid.stepVelocityGlideForTest(1000.0);
    lane.stepGlideForTest(1000.0);
    const auto rested = f.render();
    const auto cell = f.grid.cellBounds(f.row(), 0);
    for (const auto& block : f.grid.drawnBlocksForTest(f.row(), 0)) {
        const int x = juce::roundToInt(block.shape.getCentreX());
        bool moved = false;
        for (int y = cell.getY(); y < cell.getBottom(); ++y)
            moved = moved || moving.getPixelAt(x, y) != rested.getPixelAt(x, y);
        EXPECT_TRUE(moved) << "block at " << x;
        bool barMoved = false;
        const auto area = f.loudnessArea();
        for (int y = area.getY(); y < area.getBottom(); ++y)
            barMoved = barMoved || moving.getPixelAt(x, y) != rested.getPixelAt(x, y);
        EXPECT_TRUE(barMoved) << "bar part at " << x;
    }
}

// An edit of a linked clip rewrites the notes of the other clips of its group with new ids, so undoing it brings the
// shown clip's own ids back: the bars must know them as the same hits, as the grid does.
TEST(DrumMachineStackedHitsTest, AnUndoThatChangesTheNoteIdsGlidesTheBarsWithTheBlocks) {
    GlidingFixture f;
    f.setSteps(16);
    const auto twin = f.doc.duplicateClipLinked(f.clip);
    ASSERT_TRUE(twin.isValid());
    f.undo.clearUndoHistory();
    f.undo.recordTimelineChange(f.doc, [&] {
        const auto notes = f.doc.getClip(twin)->notes;
        f.doc.setNoteVelocity(notes[0].id, 40);
        f.doc.setNoteVelocity(notes[1].id, 20);
    });
    f.grid.refreshFromDoc();
    auto& lane = f.loudness();
    const auto edited = f.c().notes[0].id;
    const int low = lane.barBounds(0).getHeight();
    ASSERT_FALSE(lane.isGliding());
    f.undoOnce();
    ASSERT_NE(f.c().notes[0].id, edited) << "the undo gives the shown clip other ids";
    const int rested = lane.barBounds(0).getHeight();
    ASSERT_GT(rested, low);
    EXPECT_NEAR(f.grid.drawnVelocityForTest(f.row(), 0), 40.0f, 0.5f);
    EXPECT_NEAR(lane.drawnBarBounds(0).getHeight(), low, 1) << "the bar starts where the edit left it";
    f.grid.stepVelocityGlideForTest(1000.0);
    lane.stepGlideForTest(1000.0);
    EXPECT_FALSE(lane.isGliding());
    EXPECT_EQ(lane.drawnBarBounds(0).getHeight(), rested);
}

// The lane's parts slide with the blocks: the owner is the one clock. Two bars that fold into one keep its outer edges,
// so the slide shows between them, where the space of the finer grid closes to one pixel.
TEST(DrumMachineStackedHitsTest, TheBarPartsSlideWithTheirBlocksOnAStepChange) {
    GlidingFixture f;
    const auto lane = f.loudnessArea();
    f.editSteps(16);
    const auto start = f.render();
    f.grid.stepBlockGlideForTest(1000.0);
    const auto rested = f.render();
    const int x = juce::roundToInt(f.grid.drawnBlocksForTest(f.row(), 0).at(1).shape.getX());
    const int foot = lane.getBottom() - DrumHitLane::kBarInsetPx - 4;
    const auto empty = rested.getPixelAt(x, lane.getY() + 4);
    EXPECT_EQ(start.getPixelAt(x, foot), empty) << "the second part still stands where the finer grid had it";
    EXPECT_NE(rested.getPixelAt(x, foot), empty) << "and ends beside the first";
}
