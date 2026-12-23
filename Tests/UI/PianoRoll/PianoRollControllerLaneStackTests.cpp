// The piano roll's stacked lanes under the notes: two lanes draw and write on their own with one undo step per gesture,
// a pick of what another lane shows swaps the two, the set and heights are remembered and restored, the keys reach
// every lane, and a lane rises in and sinks away instead of popping.

#include "../Layout/NativeWindowTestGuard.h"
#include "PianoRollVelocityTestHelpers.h"
#include "Timeline/ControllerLanes.h"

#include "UI/Timeline/AutomationLaneEditor.h"

using synth::ui::AutomationLaneEditor;
using synth::ui::ControllerLaneSet;
using synth::ui::PianoRollControllerLane;
using synth::ui::PianoRollVelocityLane;

namespace {

constexpr int kVel = PianoRollControllerLane::kVelocity;

juce::KeyPress nextLaneKey() {
#if JUCE_MAC
    return juce::KeyPress('v', juce::ModifierKeys::ctrlModifier | juce::ModifierKeys::shiftModifier, 0);
#else
    return juce::KeyPress(
        'v', juce::ModifierKeys::commandModifier | juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier,
        0);
#endif
}

// A button's click arrives as a posted message: pump until it has landed, never a fixed number of pumps.
bool pumpUntil(const std::function<bool()>& done) {
    const auto deadline = juce::Time::getMillisecondCounter() + 2000;
    while (!done() && juce::Time::getMillisecondCounter() < deadline)
        juce::MessageManager::getInstance()->runDispatchLoopUntil(5);
    return done();
}

struct StackFixture : VelocityLaneFixture {
    Bed bed = makeBed({100, 60});

    StackFixture() { roll.setSize(900, 520); } // room for several lanes under half the canvas band

    PianoRollControllerLane& laneN(int i) { return *lane().laneAt(i); }

    // A point in lane `i`'s curve for `beat` and a controller value (5 px hit radius, 8 px padding).
    juce::Point<float> curveAt(int i, double beat, double value) {
        auto& curve = laneN(i).curveEditor();
        const float x = (float)(roll.beatToX(beat) - curve.getX() - laneN(i).getX() - lane().getX());
        const float pad = 8.0f;
        return {x, pad + (float)(1.0 - value / 127.0) * ((float)curve.getHeight() - 2.0f * pad)};
    }

    void drawRamp(int i, double fromBeat, double toBeat) {
        auto& curve = laneN(i).curveEditor();
        const auto from = curveAt(i, fromBeat, 0);
        const auto to = curveAt(i, toBeat, 127);
        curve.mouseDown(leftClick(curve, from));
        for (int s = 1; s <= 8; ++s)
            curve.mouseDrag(leftDrag(curve, from + (to - from) * ((float)s / 8.0f), from));
        curve.mouseUp(leftDrag(curve, to, from));
    }

    const synth::CcLane* clipLane(int cc) const { return synth::findCcLane(doc.getClip(bed.clipId)->ccLanes, cc); }
};

} // namespace

TEST(PianoRollControllerLaneStackTest, ASecondLaneShowsModWheelWhileTheFirstStaysOnVelocity) {
    StackFixture f;
    const int before = f.lane().getHeight();
    ASSERT_EQ(f.lane().addLane(), 1);
    EXPECT_EQ(f.lane().laneCount(), 2);
    EXPECT_EQ(f.laneN(0).shownController(), kVel);
    EXPECT_EQ(f.laneN(1).shownController(), synth::kModWheelController);
    EXPECT_EQ(f.lane().getHeight(), before + PianoRollVelocityLane::kDefaultHeight) << "the grid gave up the room";
    EXPECT_EQ(f.lane().laneBounds(1).getY(), f.lane().laneBounds(0).getBottom()) << "stacked under the first";
    EXPECT_EQ(f.lane().laneBounds(1).getBottom(), f.lane().getHeight());
    EXPECT_TRUE(f.laneN(1).curveEditor().isVisible());
    EXPECT_FALSE(f.lane().showsController()) << "the velocity sticks still show";
}

TEST(PianoRollControllerLaneStackTest, TwoLanesDrawAndWriteOnTheirOwnWithOneUndoStepPerGesture) {
    StackFixture f;
    f.lane().addLane(); // Mod wheel
    f.lane().addLane(); // Expression
    ASSERT_EQ(f.laneN(2).shownController(), 11);
    f.roll.setActiveTool(synth::ui::EditTool::Draw);

    f.drawRamp(1, 1.0, 3.0);
    ASSERT_NE(f.clipLane(1), nullptr);
    EXPECT_EQ(f.clipLane(11), nullptr) << "the other curve is untouched";
    f.drawRamp(2, 4.0, 6.0);
    ASSERT_NE(f.clipLane(11), nullptr);
    const auto modPoints = f.clipLane(1)->points.size();

    // A pen stroke across the velocity lane still edits the sticks.
    auto& strip = f.lane();
    const auto from = f.at(1.0, 20);
    const auto to = f.at(2.0, 20);
    strip.mouseDown(leftClick(strip, from));
    strip.mouseDrag(leftDrag(strip, to, from));
    strip.mouseUp(leftDrag(strip, to, from));
    EXPECT_LT(f.velocityOf(f.bed.notes[0]), 40);
    EXPECT_EQ(f.clipLane(1)->points.size(), modPoints);

    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_EQ(f.velocityOf(f.bed.notes[0]), 100) << "one stroke, one undo step";
    ASSERT_NE(f.clipLane(11), nullptr);
    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_EQ(f.clipLane(11), nullptr) << "the Expression ramp was its own step";
    ASSERT_NE(f.clipLane(1), nullptr) << "and the Mod wheel one is still there";
    f.undo.undo();
    f.roll.refreshFromDoc();
    EXPECT_EQ(f.clipLane(1), nullptr);
}

TEST(PianoRollControllerLaneStackTest, PickingWhatAnotherLaneShowsSwapsTheTwoLanes) {
    StackFixture f;
    f.lane().addLane();
    f.laneN(1).applyMenuResult(1000); // Velocity, from the second lane's own chip
    EXPECT_EQ(f.laneN(1).shownController(), kVel);
    EXPECT_EQ(f.laneN(0).shownController(), synth::kModWheelController);
    EXPECT_EQ(f.lane().velocityRow(), 1);
    EXPECT_EQ(f.at(1.0, 127).y, f.lane().yForVelocity(127));
    EXPECT_GT(f.lane().yForVelocity(127), (float)f.lane().laneBounds(1).getY()) << "the sticks moved to lane 2";

    f.laneN(0).applyMenuResult(11 + 1); // Expression in the first lane: nobody shows it, no swap
    EXPECT_EQ(f.laneN(0).shownController(), 11);
    EXPECT_EQ(f.laneN(1).shownController(), kVel);
    const auto menu = f.laneN(0).buildMenu();
    bool labelled = false;
    for (juce::PopupMenu::MenuItemIterator it(menu); it.next();)
        labelled |= it.getItem().text == "Velocity (swap with lane 2)";
    EXPECT_TRUE(labelled) << "the menu says the pick swaps, nothing is greyed out";
}

TEST(PianoRollControllerLaneStackTest, TheNextLaneKeyCyclesTheLaneInUseAndSkipsWhatOthersShow) {
    StackFixture f;
    f.lane().addLane();
    f.laneN(1).applyMenuResult(1 + 1); // touch lane 2 from its chip: it is the lane in use
    EXPECT_EQ(f.lane().keyLane(), 1);
    EXPECT_TRUE(f.roll.keyPressed(nextLaneKey()));
    EXPECT_EQ(f.laneN(1).shownController(), 11);
    EXPECT_EQ(f.laneN(0).shownController(), kVel) << "the other lane is untouched";
    f.roll.keyPressed(nextLaneKey());
    EXPECT_EQ(f.laneN(1).shownController(), synth::kModWheelController) << "Velocity is skipped: lane 1 has it";
    EXPECT_EQ(f.lane().shownLaneName(), "CC 1 Mod wheel") << "the toast names the lane the key changed";
}

TEST(PianoRollControllerLaneStackTest, TabReachesEveryLanesChipRemoveAddAndPlotInReadingOrder) {
    StackFixture f;
    f.lane().addLane();
    const auto stops = f.lane().tabStops();
    const std::vector<juce::Component*> want{
        &f.laneN(0).selector(),   &f.laneN(0).removeButton(), &f.lane(),
        &f.laneN(1).selector(),   &f.laneN(1).removeButton(), &f.lane().addButton(),
        &f.laneN(1).curveEditor()};
    EXPECT_EQ(stops, want);
    for (auto* stop : stops) {
        EXPECT_TRUE(stop->getWantsKeyboardFocus()) << stop->getComponentID();
        EXPECT_TRUE(stop->getTitle().isNotEmpty()) << stop->getComponentID();
    }
    EXPECT_EQ(f.laneN(1).selector().getComponentID(), "pianoRollLaneSelector2");
    EXPECT_EQ(f.laneN(1).curveEditor().getComponentID(), "pianoRollControllerCurve2");
}

TEST(PianoRollControllerLaneStackTest, AddAndRemoveAreReachableByKey) {
    StackFixture f;
    auto& add = static_cast<juce::Component&>(f.lane().addButton());
    EXPECT_TRUE(add.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(pumpUntil([&] { return f.lane().laneCount() == 2; }));
    auto& chip = static_cast<juce::Component&>(f.laneN(0).selector());
    EXPECT_TRUE(chip.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    ASSERT_EQ(f.lane().laneCount(), 1);
    EXPECT_EQ(f.laneN(0).shownController(), synth::kModWheelController) << "the Velocity lane went";
    EXPECT_EQ(f.laneN(0).selector().getComponentID(), "pianoRollLaneSelector") << "ids follow the new place";

    // Remove on the only lane hides the strip (the Velocity chip shows it again) rather than greying the button out.
    f.laneN(0).removeButton().triggerClick();
    EXPECT_TRUE(pumpUntil([&] { return !f.roll.isVelocityLaneVisible(); }));
    EXPECT_EQ(f.lane().laneCount(), 1);
}

TEST(PianoRollControllerLaneStackTest, TheSetAndHeightsAreRememberedAndANewRollRestoresThem) {
    auto props = makeScaleAssistTestProps("PianoRollControllerLaneStack");
    {
        StackFixture f;
        f.roll.setPropertiesFile(props.get());
        f.lane().addLane();
        auto& handle = f.laneN(1).resizeHandle();
        handle.mouseDown(leftClick(handle, {10.0f, 2.0f}));
        handle.mouseDrag(leftDrag(handle, {10.0f, -24.0f}, {10.0f, 2.0f}));
        handle.mouseUp(leftClick(handle, {10.0f, -24.0f}));
        EXPECT_EQ(f.lane().laneBounds(1).getHeight(), PianoRollVelocityLane::kDefaultHeight + 26);
        EXPECT_EQ(f.lane().laneBounds(0).getHeight(), PianoRollVelocityLane::kDefaultHeight) << "only that lane grew";
        f.laneN(1).applyMenuResult(74 + 1);
    }
    EXPECT_EQ(props->getValue("pianoRollControllerLanes"), "v:64;74:90");
    StackFixture g;
    g.roll.setPropertiesFile(props.get());
    ASSERT_EQ(g.lane().laneCount(), 2);
    EXPECT_EQ(g.laneN(1).shownController(), 74);
    EXPECT_EQ(g.lane().laneBounds(1).getHeight(), 90);
    EXPECT_EQ(g.lane().getHeight(), 64 + 90);
    EXPECT_FALSE(g.lane().isLaneSliding()) << "a restore lands at once";
    props->getFile().deleteFile();
}

// Regression guard: a lane dragged past half the editor stops there and never squashes the lanes above it.
TEST(PianoRollControllerLaneStackTest, ALaneDraggedPastTheCapStopsThereAndTheOthersKeepTheirSize) {
    StackFixture f;
    f.lane().addLane();
    const int half = (f.roll.getHeight() - f.roll.canvasTop()) / 2;
    auto& handle = f.laneN(1).resizeHandle();
    handle.mouseDown(leftClick(handle, {10.0f, 2.0f}));
    for (int step = 1; step <= 10; ++step) {
        const float screenY = (float)(f.laneN(1).getScreenY() + 2 - 100 * step);
        handle.mouseDrag(leftDrag(handle, {10.0f, screenY - (float)handle.getScreenY()}, {10.0f, 2.0f}));
        EXPECT_EQ(f.lane().laneBounds(0).getHeight(), PianoRollVelocityLane::kDefaultHeight) << "step " << step;
    }
    handle.mouseUp(leftClick(handle, {10.0f, 2.0f}));
    EXPECT_EQ(f.lane().getHeight(), half);
    EXPECT_EQ(f.lane().laneBounds(0).getHeight(), PianoRollVelocityLane::kDefaultHeight);
    EXPECT_EQ(f.lane().laneBounds(1).getHeight(), half - PianoRollVelocityLane::kDefaultHeight);
    EXPECT_EQ(f.lane().laneSet()[1].height, half - PianoRollVelocityLane::kDefaultHeight) << "what is remembered";
}

TEST(PianoRollControllerLaneStackTest, WithNothingRememberedTheStripIsOneVelocityLaneAtTheOldHeight) {
    auto props = makeScaleAssistTestProps("PianoRollControllerLaneStackDefault");
    props->setValue("pianoRollVelocityLaneHeight", 80);
    StackFixture f;
    f.roll.setPropertiesFile(props.get());
    ASSERT_EQ(f.lane().laneCount(), 1);
    EXPECT_EQ(f.laneN(0).shownController(), kVel);
    EXPECT_EQ(f.lane().getHeight(), 80);
    props->getFile().deleteFile();
}

// Frame test: half way through its rise the new lane has its full height, the grid has given up half of it, and the
// lane shows its top half above the strip's bottom edge (revealed, never squashed).
TEST(PianoRollControllerLaneStackTest, AnAddedLaneRisesInFromTheBottomEdge) {
    StackFixture f;
    const int before = f.lane().getHeight();
    const int gridBefore = f.roll.canvasBottom();
    f.lane().addLane();
    f.lane().setLaneSlideProgressForTest(1, 0.5f);
    EXPECT_EQ(f.lane().getHeight(), before + PianoRollVelocityLane::kDefaultHeight / 2);
    EXPECT_EQ(f.roll.canvasBottom(), gridBefore - PianoRollVelocityLane::kDefaultHeight / 2);
    EXPECT_EQ(f.lane().laneBounds(0).getHeight(), before) << "the first lane keeps its size and rides up";
    EXPECT_EQ(f.lane().laneBounds(1).getY(), before);
    EXPECT_EQ(f.lane().laneBounds(1).getHeight(), PianoRollVelocityLane::kDefaultHeight);
    EXPECT_EQ(f.lane().addButton().getBottom(),
              f.laneN(0).removeButton().getBottom() + PianoRollVelocityLane::kDefaultHeight / 2)
        << "the add button rides the bottom edge, level with the new lane's remove button once it is in";
    f.lane().setLaneSlideProgressForTest(1, 0.0f);
    EXPECT_EQ(f.lane().getHeight(), before);
    f.lane().setLaneSlideProgressForTest(1, 1.0f);
    EXPECT_EQ(f.lane().getHeight(), before + PianoRollVelocityLane::kDefaultHeight);
}

// Frame test on screen: the removed lane's picture keeps its slot and shrinks it while the lane below rises to close
// it.
TEST(PianoRollControllerLaneStackTest, ARemovedLaneSinksAwayInTheSlotItLeft) {
    if (juce::Desktop::getInstance().getDisplays().getPrimaryDisplay() == nullptr)
        GTEST_SKIP() << "needs a display";
    if (nativeWindowsAbortHere())
        GTEST_SKIP() << "native windows abort the process under the ASAN job's Xvfb";
    StackFixture f;
    f.lane().addLane();
    f.lane().addLane();
    juce::Component window;
    window.setBounds(0, 0, f.roll.getWidth(), f.roll.getHeight());
    window.addAndMakeVisible(f.roll);
    window.addToDesktop(0);
    window.setVisible(true);
    ASSERT_TRUE(f.lane().isShowing());
    const int full = f.lane().getHeight();
    const int middle = f.lane().laneBounds(1).getHeight();

    ASSERT_TRUE(f.lane().removeLane(1));
    EXPECT_EQ(f.lane().laneCount(), 2);
    EXPECT_EQ(f.lane().getHeight(), full) << "nothing jumps on the frame of the remove";
    EXPECT_EQ(f.lane().laneBounds(1).getY(), f.lane().laneBounds(0).getBottom() + middle);
    f.lane().setLaneSlideProgressForTest(-1, 0.5f);
    EXPECT_EQ(f.lane().getHeight(), full - middle / 2);
    EXPECT_EQ(f.lane().laneBounds(1).getY(), f.lane().laneBounds(0).getBottom() + middle / 2);
    f.lane().setLaneSlideProgressForTest(-1, 0.0f);
    EXPECT_EQ(f.lane().getHeight(), full - middle);
    EXPECT_EQ(f.lane().laneBounds(1).getY(), f.lane().laneBounds(0).getBottom());
    window.removeChildComponent(&f.roll);
}

// With Animations Off a remove lands at once: no picture, no slot.
TEST(PianoRollControllerLaneStackTest, OffScreenOrWithAnimationsOffARemoveLandsAtOnce) {
    StackFixture f;
    f.lane().addLane();
    const int one = f.lane().laneBounds(0).getHeight();
    ASSERT_TRUE(f.lane().removeLane(1));
    EXPECT_FALSE(f.lane().isLaneSliding());
    EXPECT_EQ(f.lane().getHeight(), one);
}
