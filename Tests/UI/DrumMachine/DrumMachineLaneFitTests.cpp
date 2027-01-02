// Open lanes in a short panel: the drum rows and the header stay clear with any number of lanes, the ones that do not
// fit are clipped to the lanes' own area. The sizes are the drum machine's at the bottom panel's default (and smallest)
// height: 152 px, 34 of them the ruler's band.

#include "DrumMachineGrooveFixture.h"
#include "UI/DrumMachine/DrumLaneScroller.h"
#include "UI/Theme/PanelEdge.h"

using drumtest::AnimationModeGuard;
using drumtest::GrooveFixture;
using drumtest::inLane;
using synth::ui::DrumMachineComponent;

namespace {

constexpr int kDefaultPanelGridHeight = 152;
constexpr int kRulerBand = 34;

struct ShortPanelFixture : GrooveFixture {
    ShortPanelFixture()
        : GrooveFixture(kDefaultPanelGridHeight) {
        grid.setRulerBandHeight(kRulerBand);
        grid.resized();
    }
};

/** What of the lane is on screen, in the grid's coordinates: its bounds cut to the window it sits in. */
juce::Rectangle<int> onScreen(DrumMachineComponent& grid, juce::Component& lane) {
    auto* window = lane.getParentComponent();
    return grid.getLocalArea(window, lane.getBounds())
        .getIntersection(grid.getLocalArea(window, window->getLocalBounds()));
}

void expectRowsAndHeaderClear(DrumMachineComponent& grid) {
    const auto rows = grid.gridRegion();
    EXPECT_GE(rows.getHeight(), DrumMachineComponent::kRowHeight) << "a drum row stays in view";
    for (int i = 0; i < synth::ui::kDrumLaneKindCount; ++i) {
        auto& lane = grid.getLane(static_cast<DrumLaneKind>(i));
        const auto area = onScreen(grid, lane);
        if (!lane.isVisible() || area.isEmpty())
            continue;
        SCOPED_TRACE(i);
        EXPECT_GE(area.getY(), rows.getBottom()) << "a lane never covers the rows";
        EXPECT_GE(area.getY(), grid.canvasTop()) << "or the header";
        EXPECT_LE(area.getBottom(), grid.getLaneChips().getY());
    }
}

} // namespace

TEST(DrumMachineLaneFitTest, OneTwoAndFiveLanesLeaveARowAndTheHeaderClear) {
    for (const int count : {1, 2, 5}) {
        SCOPED_TRACE(count);
        ShortPanelFixture f;
        for (int i = 0; i < count; ++i)
            f.showLane(static_cast<DrumLaneKind>(i));
        expectRowsAndHeaderClear(f.grid);
        for (int i = 0; i < count; ++i)
            EXPECT_GE(f.grid.getLane(static_cast<DrumLaneKind>(i)).getHeight(), DrumMachineComponent::kMinLaneHeight);
        const auto last = static_cast<DrumLaneKind>(count - 1);
        EXPECT_EQ(onScreen(f.grid, f.grid.getLane(last)).getHeight(), f.grid.getLane(last).getHeight())
            << "the lane just opened is scrolled into view";
    }
}

TEST(DrumMachineLaneFitTest, ATallerPanelKeepsThreeRowsAboveFiveLanes) {
    GrooveFixture f(320);
    for (int i = 0; i < synth::ui::kDrumLaneKindCount; ++i)
        f.showLane(static_cast<DrumLaneKind>(i));
    EXPECT_GE(f.grid.gridRegion().getHeight(), 3 * DrumMachineComponent::kRowHeight);
    expectRowsAndHeaderClear(f.grid);
}

namespace {

constexpr auto kLast = DrumLaneKind::Condition;

struct FiveLanes : ShortPanelFixture {
    FiveLanes() {
        for (int i = 0; i < synth::ui::kDrumLaneKindCount; ++i)
            showLane(static_cast<DrumLaneKind>(i));
    }
    synth::ui::DrumLaneScroller& lanes() { return grid.getLaneScroller(); }
};

/** A wheel event over `over`, bubbling to its parents the way the app delivers it. */
void wheelOver(juce::Component& over, float deltaY, int mods = 0) {
    const juce::Point<float> at{20.0f, 5.0f};
    over.mouseWheelMove(makeRollMouseEvent(over, at, juce::ModifierKeys(mods), false, at), wheelOnY(deltaY));
}

} // namespace

TEST(DrumMachineLaneFitTest, TheRowsAndHeaderStayClearOnEveryFrameOfALaneGrowingAndFolding) {
    AnimationModeGuard full(synth::ui::AnimationMode::full);
    ShortPanelFixture f;
    f.showLane(DrumLaneKind::Loudness);
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    for (const bool growing : {true, false}) {
        f.clickChip(kLast);
        for (const double ms : {1.0, 40.0, 80.0, 120.0}) {
            SCOPED_TRACE((growing ? "growing at " : "folding at ") + std::to_string(ms));
            f.grid.stepLaneMotionForTest(ms);
            expectRowsAndHeaderClear(f.grid);
        }
        f.grid.finishMotionsForTest();
        expectRowsAndHeaderClear(f.grid);
    }
    EXPECT_EQ(f.grid.getLaneScroller().getScrollOffset(), 0) << "one lane fits: nothing left to scroll";
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(DrumMachineLaneFitTest, TheScrollBarShowsOnlyWhileThereIsMoreAndCoversNoStep) {
    ShortPanelFixture f;
    f.showLane(DrumLaneKind::Loudness);
    auto& bar = f.grid.getLaneScroller().getScrollBar();
    EXPECT_FALSE(bar.isVisible());
    f.showLane(DrumLaneKind::Chance);
    EXPECT_TRUE(bar.isVisible());
    EXPECT_LE(f.grid.getLocalArea(&bar, bar.getLocalBounds()).getRight(), f.grid.gridRegion().getX());
    f.clickChip(DrumLaneKind::Chance);
    f.grid.finishMotionsForTest();
    EXPECT_FALSE(bar.isVisible());
}

TEST(DrumMachineLaneFitTest, TheScrollBarIsDrawnAndDragsAtTheDefaultHeight) {
    FiveLanes f;
    auto& bar = f.lanes().getScrollBar();
    ASSERT_LT(bar.getHeight(), 44) << "shorter than juce::ScrollBar draws on its own";
    const auto image = bar.createComponentSnapshot(bar.getLocalBounds());
    int painted = 0;
    for (int y = 0; y < image.getHeight(); ++y)
        painted += image.getPixelAt(image.getWidth() / 2, y).getAlpha() > 0 ? 1 : 0;
    EXPECT_GT(painted, 0);

    // scrolled to the last lane, so the thumb is at the bottom: drag it up to the top
    const juce::Point<float> from{3.0f, (float)bar.getHeight() - 3.0f};
    const juce::Point<float> to{3.0f, -20.0f};
    bar.mouseDown(makeRollMouseEvent(bar, from, juce::ModifierKeys::leftButtonModifier, false, from));
    bar.mouseDrag(makeRollMouseEvent(bar, to, juce::ModifierKeys::leftButtonModifier, true, from));
    bar.mouseUp(makeRollMouseEvent(bar, to, juce::ModifierKeys::leftButtonModifier, true, from));
    EXPECT_EQ(f.lanes().getScrollOffset(), 0);
}

TEST(DrumMachineLaneFitTest, AWheelOverOverflowingLanesScrollsThemAndNotTheRows) {
    FiveLanes f;
    auto& lane = f.grid.getLane(DrumLaneKind::Condition);
    const int end = f.lanes().getMaxScrollOffset();
    ASSERT_GT(end, 0);
    ASSERT_EQ(f.lanes().getScrollOffset(), end);
    const double rows = f.grid.getScrollYForTest();
    wheelOver(lane, 0.25f); // up: towards the first lane
    EXPECT_LT(f.lanes().getScrollOffset(), end);
    for (int i = 0; i < 20; ++i)
        wheelOver(lane, -0.25f);
    EXPECT_EQ(f.lanes().getScrollOffset(), end) << "stops at the last lane";
    EXPECT_EQ(f.grid.getScrollYForTest(), rows) << "and never spills into the drum rows";
}

TEST(DrumMachineLaneFitTest, AWheelOverLanesThatFitStillScrollsTheRows) {
    ShortPanelFixture f;
    f.showLane(DrumLaneKind::Loudness);
    wheelOver(f.grid.getLane(DrumLaneKind::Loudness), -0.25f);
    EXPECT_GT(f.grid.getScrollYForTest(), 0.0);
}

TEST(DrumMachineLaneFitTest, AShiftWheelOverTheLanesStillScrollsTheBeats) {
    FiveLanes f;
    const int offset = f.lanes().getScrollOffset();
    const double first = f.grid.getViewState().firstVisibleBeat;
    wheelOver(f.grid.getLane(kLast), -0.25f, juce::ModifierKeys::shiftModifier);
    EXPECT_GT(f.grid.getViewState().firstVisibleBeat, first);
    EXPECT_EQ(f.lanes().getScrollOffset(), offset);
}

TEST(DrumMachineLaneFitTest, TheKeyboardBringsItsLaneIntoViewAndAMousePressLeavesItStill) {
    FiveLanes f;
    const int end = f.lanes().getScrollOffset();
    f.lanes().focusOfChildComponentChanged(juce::Component::focusChangedByMouseClick);
    EXPECT_EQ(f.lanes().getScrollOffset(), end);
    f.lanes().revealLane(static_cast<int>(DrumLaneKind::Loudness));
    EXPECT_EQ(f.lanes().getScrollOffset(), 0);
    EXPECT_EQ(onScreen(f.grid, f.grid.getLane(DrumLaneKind::Loudness)).getHeight(),
              f.grid.getLane(DrumLaneKind::Loudness).getHeight());
}

TEST(DrumMachineLaneFitTest, ARampInAScrolledLaneHeldAtTheRightEdgeScrollsTheGrid) {
    FiveLanes f;
    f.addHits(36, {0, 4, 8, 12, 16, 20, 24, 28});
    f.grid.setHorizontalView(400.0, 0.0);
    auto& lane = f.grid.getLane(kLast);
    const auto press = inLane(lane, 0, 0.9f);
    const juce::Point<float> edge{static_cast<float>(lane.getWidth() - 2), press.y};
    lane.mouseDown(leftClick(lane, press));
    lane.mouseDrag(leftDrag(lane, edge, press));
    for (int i = 0; i < 30; ++i)
        f.grid.tickEdgeScrollForTest();
    EXPECT_GT(f.grid.getViewState().firstVisibleBeat, 0.0);
    lane.mouseUp(leftDrag(lane, edge, press));
}

namespace {

juce::Image paintedBy(juce::Component& c) {
    juce::Image image(juce::Image::ARGB, c.getWidth(), c.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    c.paintEntireComponent(g, false);
    return image;
}

/** The lane window's edge: one row, right above the window, over the full width, name gutter included. */
void expectLaneEdge(DrumMachineComponent& grid, const juce::String& when) {
    SCOPED_TRACE(when.toStdString());
    const auto& theme = synth::theme::themeOf(grid);
    const auto edge = synth::theme::panelEdgeColour(theme.colors);
    const auto image = paintedBy(grid);
    const int y = grid.getLaneScroller().getY() - 1;
    ASSERT_GT(grid.getLaneScroller().getHeight(), 0);
    for (int x = 0; x < image.getWidth(); ++x)
        ASSERT_EQ(image.getPixelAt(x, y).toString(), edge.toString()) << "x " << x;
    EXPECT_NE(image.getPixelAt(2, y - 2).toString(), edge.toString()) << "one line, not a band";
}

} // namespace

// Regression test for FRO3433: the edge stays at the top of the lane window however many lanes it holds.
TEST(DrumMachineLaneFitTest, TheLaneWindowsEdgeStaysOnItsTopWithOneLaneAllLanesScrolledAndMidReveal) {
    AnimationModeGuard full(synth::ui::AnimationMode::full);
    ShortPanelFixture f;
    f.showLane(DrumLaneKind::Loudness);
    expectLaneEdge(f.grid, "one lane");
    for (int i = 1; i < synth::ui::kDrumLaneKindCount; ++i)
        f.showLane(static_cast<DrumLaneKind>(i));
    expectLaneEdge(f.grid, "all lanes");
    f.grid.getLaneScroller().setScrollOffset(0);
    expectLaneEdge(f.grid, "scrolled to the top");
    f.grid.getLaneScroller().setScrollOffset(f.grid.getLaneScroller().getMaxScrollOffset());
    expectLaneEdge(f.grid, "scrolled to the bottom");

    ShortPanelFixture moving;
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    moving.clickChip(DrumLaneKind::Loudness);
    moving.grid.stepLaneMotionForTest(40.0);
    expectLaneEdge(moving.grid, "mid-reveal");
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(DrumMachineLaneFitTest, NoLaneEdgeIsDrawnWithNoLaneOpen) {
    ShortPanelFixture f;
    const auto edge = synth::theme::panelEdgeColour(synth::theme::themeOf(f.grid).colors);
    ASSERT_EQ(f.grid.getLaneScroller().getHeight(), 0);
    const auto image = paintedBy(f.grid);
    const int y = f.grid.getLaneScroller().getY() - 1;
    EXPECT_NE(image.getPixelAt(2, y).toString(), edge.toString());
    EXPECT_NE(image.getPixelAt(image.getWidth() - 2, y).toString(), edge.toString());
}
