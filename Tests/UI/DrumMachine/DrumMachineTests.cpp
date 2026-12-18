// The drum machine step grid: cell mapping, editing gestures as undo steps, rows, steps per bar, the panel hosting
// and the keyboard and screen-reader paths.

#include "../PianoRoll/PianoRollTestHelpers.h"
#include "Timeline/TimelineSnapshot.h"
#include "UI/DrumMachine/DrumMachineComponent.h"
#include "UI/DrumMachine/DrumMachineHost.h"
#include "UI/Graph/CardWidgets/CardSegmentedSwitch.h"
#include "UI/Layout/EditorTabWalk.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Theme/BuiltInThemes.h"

#include <set>

using synth::ui::DrumMachineComponent;

namespace {

struct DrumFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    DrumMachineComponent grid;
    synth::TrackId track;
    ClipId clip;
    std::vector<std::pair<int, bool>> auditions;

    DrumFixture() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        track = doc.addTrack(TrackKind::Midi, "Drums");
        clip = doc.addClip(track, 0.0, 8.0, "Beat 1");
        grid.setTimelineDoc(&doc);
        grid.setUndoManager(&undo);
        grid.setSize(1000, 320);
        grid.onAuditionNote = [this](int pitch, float, bool on) { auditions.emplace_back(pitch, on); };
        grid.openClip(clip);
    }

    juce::Point<float> centre(int pitch, int step) {
        const int row = grid.rowOfPitch(pitch);
        EXPECT_GE(row, 0) << "pitch " << pitch << " has a row";
        return centreOf(grid.cellBounds(row, step));
    }
    void click(int pitch, int step, int mods = 0) {
        const auto p = centre(pitch, step);
        grid.mouseDown(leftClick(grid, p, mods));
        grid.mouseUp(leftClick(grid, p, mods));
    }
    const synth::Clip& c() { return *doc.getClip(clip); }
};

} // namespace

TEST(DrumMachineGridTest, ClickAddsOneNoteAtTheCellStartAsOneUndoStep) {
    DrumFixture f;
    f.click(38, 4);
    ASSERT_EQ(f.c().notes.size(), 1u);
    EXPECT_EQ(f.c().notes[0].pitch, 38);
    EXPECT_DOUBLE_EQ(f.c().notes[0].startBeat, 1.0) << "step 4 of 16 per 4/4 bar is beat 1";
    EXPECT_DOUBLE_EQ(f.c().notes[0].lengthBeats, 0.25);
    EXPECT_EQ(f.c().notes[0].velocity, 100);
    f.undo.undo();
    EXPECT_TRUE(f.c().notes.empty()) << "the whole click was one undo step";
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineGridTest, AddingAHitAuditionsItOnceNoteOnThenOff) {
    DrumFixture f;
    f.click(36, 0);
    ASSERT_EQ(f.auditions.size(), 2u);
    EXPECT_EQ(f.auditions[0], std::make_pair(36, true));
    EXPECT_EQ(f.auditions[1], std::make_pair(36, false));
}

TEST(DrumMachineGridTest, ClickingAnOccupiedCellRemovesEveryNoteOfThatPitchStartingInIt) {
    DrumFixture f;
    f.doc.addNote(f.clip, makeNote(1.0, 38, 0.25));
    f.doc.addNote(f.clip, makeNote(1.1, 38, 0.1));  // same cell (step 4 spans 1.0 to 1.25)
    f.doc.addNote(f.clip, makeNote(1.0, 36, 0.25)); // other pitch, same step
    f.grid.refreshFromDoc();
    f.undo.clearUndoHistory();
    f.click(38, 4);
    ASSERT_EQ(f.c().notes.size(), 1u);
    EXPECT_EQ(f.c().notes[0].pitch, 36);
    f.undo.undo();
    EXPECT_EQ(f.c().notes.size(), 3u);
}

TEST(DrumMachineGridTest, ShiftClickAddsAnAccentAndTogglesAnExistingOne) {
    DrumFixture f;
    f.click(42, 2, juce::ModifierKeys::shiftModifier);
    ASSERT_EQ(f.c().notes.size(), 1u);
    EXPECT_EQ(f.c().notes[0].velocity, 127);
    f.click(42, 2, juce::ModifierKeys::shiftModifier);
    ASSERT_EQ(f.c().notes.size(), 1u);
    EXPECT_EQ(f.c().notes[0].velocity, 100) << "toggled back off";
    f.click(42, 2, juce::ModifierKeys::shiftModifier);
    EXPECT_EQ(f.c().notes[0].velocity, 127);
}

TEST(DrumMachineGridTest, DraggingAHitSetsItsLoudnessAndCommitsOnce) {
    DrumFixture f;
    f.doc.addNote(f.clip, makeNote(0.0, 36, 0.25));
    f.grid.refreshFromDoc();
    f.undo.clearUndoHistory();
    const auto start = f.centre(36, 0);
    f.grid.mouseDown(leftClick(f.grid, start));
    for (int dy = -10; dy >= -30; dy -= 10)
        f.grid.mouseDrag(leftDrag(f.grid, start + juce::Point<float>(0.0f, (float)dy), start));
    EXPECT_EQ(f.c().notes[0].velocity, 100) << "nothing is written while the drag is live";
    EXPECT_GT(f.grid.getCellVelocity(f.grid.rowOfPitch(36), 0), 100) << "but the cell previews it";
    f.grid.mouseUp(leftDrag(f.grid, start + juce::Point<float>(0.0f, -30.0f), start));
    EXPECT_EQ(f.c().notes.size(), 1u) << "a drag never removes the hit";
    EXPECT_EQ(f.c().notes[0].velocity, 127) << "100 plus 30 px of drag clamps at 127";
    f.undo.undo();
    EXPECT_EQ(f.c().notes[0].velocity, 100);
    EXPECT_FALSE(f.undo.canUndo()) << "one undo step for the whole drag";
}

namespace {

// A grid with one snare hit at step 2 (velocity 100) whose velocity glide runs as if on screen.
struct AccentGlideFixture : DrumFixture {
    AccentGlideFixture() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::full);
        synth::ui::setReducedMotionForTest(false);
        doc.addNote(clip, makeNote(0.5, 38, 0.25));
        grid.refreshFromDoc();
        grid.finishMotionsForTest();
        grid.forceVelocityGlideForTest(true);
        grid.setSelectedPitch(38);
    }
    ~AccentGlideFixture() {
        synth::ui::setAnimationMode(synth::ui::AnimationMode::followSystem);
        synth::ui::setReducedMotionForTest(std::nullopt);
    }
    int row() { return grid.rowOfPitch(38); }
    float fill() { return grid.drawnVelocityForTest(row(), 2); }
    float tick() { return grid.accentTickForTest(row(), 2); }
    void expectEasesTo(float fillEnd, float tickEnd) {
        const float fillStart = fillEnd > 100.0f ? 100.0f : 127.0f;
        EXPECT_NEAR(fill(), fillStart, 0.5f) << "the click's first frame is still the old height";
        grid.stepVelocityGlideForTest(40.0);
        EXPECT_GT(tick(), 0.0f) << "one tick in, the accent tick is part-way";
        EXPECT_LT(tick(), 1.0f);
        EXPECT_GT(std::abs(fill() - fillStart), 0.5f);
        EXPECT_LT(std::abs(fill() - fillEnd), std::abs(fillStart - fillEnd));
        grid.stepVelocityGlideForTest(1000.0);
        EXPECT_FLOAT_EQ(fill(), fillEnd);
        EXPECT_FLOAT_EQ(tick(), tickEnd);
        EXPECT_FALSE(grid.isVelocityGlideActive());
    }
};

} // namespace

// Regression test for FRO2983: a Shift+click on a hit popped its fill and accent tick to full in one frame.
TEST(DrumMachineGridTest, ShiftClickOnAHitEasesItsFillAndAccentTickBothWays) {
    AccentGlideFixture f;
    ASSERT_FLOAT_EQ(f.fill(), 100.0f);
    f.click(38, 2, juce::ModifierKeys::shiftModifier);
    ASSERT_EQ(f.c().notes[0].velocity, 127);
    f.expectEasesTo(127.0f, 1.0f);
    f.click(38, 2, juce::ModifierKeys::shiftModifier);
    ASSERT_EQ(f.c().notes[0].velocity, 100);
    f.expectEasesTo(100.0f, 0.0f);
}

TEST(DrumMachineGridTest, TheKeyboardAccentToggleEasesLikeTheShiftClick) {
    AccentGlideFixture f;
    f.grid.setFocusCell({f.row(), 2});
    const juce::KeyPress accent(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0);
    ASSERT_TRUE(f.grid.keyPressed(accent));
    f.expectEasesTo(127.0f, 1.0f);
    ASSERT_TRUE(f.grid.keyPressed(accent));
    f.expectEasesTo(100.0f, 0.0f);
}

TEST(DrumMachineGridTest, ADragOfAHitAndALoudnessStepNeverEaseTheFill) {
    AccentGlideFixture f;
    const auto start = f.centre(38, 2);
    f.grid.mouseDown(leftClick(f.grid, start));
    f.grid.mouseDrag(leftDrag(f.grid, start + juce::Point<float>(0.0f, -10.0f), start));
    EXPECT_GT(f.grid.getCellVelocity(f.row(), 2), 100) << "the cell previews the pointer at once";
    EXPECT_FALSE(f.grid.isVelocityGlideActive());
    f.grid.mouseUp(leftDrag(f.grid, start + juce::Point<float>(0.0f, -10.0f), start));
    EXPECT_FALSE(f.grid.isVelocityGlideActive()) << "a drag's commit lands with no easing";
    const float landed = f.fill();
    EXPECT_FLOAT_EQ(landed, (float)f.c().notes[0].velocity);

    f.grid.setFocusCell({f.row(), 2});
    ASSERT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_FALSE(f.grid.isVelocityGlideActive()) << "a loudness step lands at once";
    EXPECT_FLOAT_EQ(f.fill(), (float)f.c().notes[0].velocity);
}

TEST(DrumMachineGridTest, RowsWithHitsAreAlwaysShownIncludingOffTablePitches) {
    DrumFixture f;
    EXPECT_EQ(f.grid.getLaneCount(), 8) << "the default rows";
    EXPECT_LT(f.grid.rowOfPitch(51), 0) << "Ride is behind Show all drums";
    f.doc.addNote(f.clip, makeNote(0.0, 51, 0.25));
    f.doc.addNote(f.clip, makeNote(0.0, 70, 0.25));
    f.grid.refreshFromDoc();
    f.grid.finishMotionsForTest();
    EXPECT_GE(f.grid.rowOfPitch(51), 0) << "a pitch holding a note is always shown";
    ASSERT_GE(f.grid.rowOfPitch(70), 0) << "so is a pitch outside the table";
    EXPECT_EQ(f.grid.getLaneCount(), 10);
    f.grid.setFocusCell({f.grid.rowOfPitch(70), 0});
    EXPECT_TRUE(f.grid.getAccessibilityValueText().startsWith("Note 70, step 1"));
}

TEST(DrumMachineGridTest, ShowAllDrumsAddsTheRestOfTheKit) {
    DrumFixture f;
    f.grid.setShowAllDrums(true);
    f.grid.finishMotionsForTest();
    EXPECT_EQ(f.grid.getLaneCount(), 20);
    EXPECT_GE(f.grid.rowOfPitch(51), 0);
}

TEST(DrumMachineGridTest, StepsPerBarChangeKeepsNotesWhereTheyAreInTime) {
    DrumFixture f;
    f.doc.addNote(f.clip, makeNote(1.0, 36, 0.25));
    f.grid.refreshFromDoc();
    f.undo.clearUndoHistory();
    f.grid.getStepsCombo().setSelectedId(1, juce::sendNotificationSync); // 8 per bar
    EXPECT_EQ(f.c().stepsPerBar, 8);
    EXPECT_DOUBLE_EQ(f.c().notes[0].startBeat, 1.0);
    EXPECT_EQ(f.grid.getStepCount(), 16);
    EXPECT_EQ(f.grid.getCellVelocity(f.grid.rowOfPitch(36), 2), 100) << "beat 1 is step 2 of 8 per bar";
    f.undo.undo();
    EXPECT_EQ(f.c().stepsPerBar, 16);
}

TEST(DrumMachineGridTest, MuteAndSoloToggleThroughTheClipAsOneUndoStep) {
    DrumFixture f;
    f.grid.getRowLabels().getMuteButton(42)->setToggleState(true, juce::dontSendNotification);
    f.grid.getRowLabels().getMuteButton(42)->onClick();
    EXPECT_EQ(f.c().mutedPitches, (std::vector<int>{42}));
    f.undo.undo();
    EXPECT_TRUE(f.c().mutedPitches.empty());
}

TEST(DrumMachineGridTest, KeyboardTogglesHitAccentAndLoudness) {
    DrumFixture f;
    f.grid.setFocusCell({f.grid.rowOfPitch(38), 3});
    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_EQ(f.c().notes.size(), 1u);
    EXPECT_EQ(f.c().notes[0].velocity, 100);
    EXPECT_TRUE(f.grid.getAccessibilityValueText().contains("Snare, step 4, hit, loudness 100"));
    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_EQ(f.c().notes[0].velocity, 127);
    EXPECT_TRUE(f.grid.getAccessibilityValueText().endsWith("accent"));
    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::downKey, juce::ModifierKeys::shiftModifier, 0)));
    EXPECT_EQ(f.c().notes[0].velocity, 117);
    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_TRUE(f.c().notes.empty());
    EXPECT_TRUE(f.grid.getAccessibilityValueText().endsWith("empty"));
}

TEST(DrumMachineGridTest, ArrowKeysMoveTheFocusCellAndEscapeCloses) {
    DrumFixture f;
    bool closed = false;
    f.grid.onCloseRequested = [&] { closed = true; };
    f.grid.setFocusCell({0, 0});
    f.grid.keyPressed(juce::KeyPress(juce::KeyPress::rightKey));
    f.grid.keyPressed(juce::KeyPress(juce::KeyPress::downKey));
    EXPECT_EQ(f.grid.getFocusCell(), (DrumMachineComponent::Cell{1, 1}));
    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::escapeKey)));
    EXPECT_FALSE(f.grid.isOpen());
    EXPECT_TRUE(closed);
}

namespace {
// Tab and Shift+Tab as they reach the grid's walk: from the focused control's KeyListener chain on the grid.
struct HeaderWalk {
    DrumFixture& f;
    juce::Component* focused;
    juce::StringArray visited;

    explicit HeaderWalk(DrumFixture& fixture)
        : f(fixture)
        , focused(&fixture.grid) {
        f.grid.getTabWalk().setFocusHooksForTest({[this] { return focused; },
                                                  [this](juce::Component& to) {
                                                      focused = &to;
                                                      visited.add(to.getComponentID());
                                                  }});
    }
    bool press(bool forward) {
        return f.grid.getTabWalk().keyPressed(
            juce::KeyPress(juce::KeyPress::tabKey,
                           forward ? juce::ModifierKeys::noModifiers : juce::ModifierKeys::shiftModifier, 0),
            &f.grid);
    }
    // An arrow that reached the grid's listener because the focused stop did not use it (or, with Alt, a stop that
    // does).
    bool arrow(bool right, int mods = juce::ModifierKeys::noModifiers) {
        return f.grid.getTabWalk().keyPressed(
            juce::KeyPress(right ? juce::KeyPress::rightKey : juce::KeyPress::leftKey, juce::ModifierKeys(mods), 0),
            &f.grid);
    }
};
const juce::StringArray kHeaderOrder{"drumBackChip", "drumViewSwitch",  "drumPlayClip", "drumHearNotes",
                                     "drumShowAll",  "drumStepsPerBar", "drumSwing",    "drumHumanise",
                                     "drumIdeas",    "drumMachineGrid"};
} // namespace

// Regression test for FRO1047: Tab from the grid jumped to the next region, so no header control was reachable.
TEST(DrumMachineGridTest, TabFromTheGridWalksTheHeaderInScreenOrderThenLeaves) {
    DrumFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < kHeaderOrder.size(); ++i)
        ASSERT_TRUE(walk.press(true)) << "Tab " << i + 1 << " is claimed";
    EXPECT_EQ(walk.visited, kHeaderOrder);
    EXPECT_EQ(walk.focused, &f.grid);
    EXPECT_FALSE(walk.press(true)) << "the Tab after a full walk goes on to the next region";
    EXPECT_TRUE(walk.press(true)) << "and the walk is ready again for the next visit";
}

// Regression test for FRO1549: the header is a bar of controls, so Left and Right step along it like the Timeline's and
// the Mixer's top bars.
TEST(DrumMachineGridTest, RightAndLeftOnAHeaderStopStepAlongTheHeaderAndTheEndsReturnToTheGrid) {
    DrumFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    EXPECT_FALSE(walk.arrow(true)) << "on the grid the arrows keep moving the focus cell";
    ASSERT_TRUE(walk.press(true)); // Clips, the first stop
    for (int i = 1; i < kHeaderOrder.size() - 1; ++i) {
        ASSERT_TRUE(walk.arrow(true, i % 2 == 0 ? juce::ModifierKeys::noModifiers : juce::ModifierKeys::altModifier));
        EXPECT_EQ(walk.visited.strings.getLast(), kHeaderOrder[i]) << "Right (or Alt+Right) steps to the next stop";
    }
    ASSERT_TRUE(walk.arrow(true));
    EXPECT_EQ(walk.focused, &f.grid) << "Right past Ideas hands focus back to the grid";
    EXPECT_TRUE(walk.press(true)) << "and the next Tab enters the header again, as after a fresh visit";
    EXPECT_EQ(walk.visited.strings.getLast(), "drumBackChip");
    ASSERT_TRUE(walk.arrow(false));
    EXPECT_EQ(walk.focused, &f.grid) << "Left before the first stop hands focus back to the grid";
}

// The drum/piano roll switch is a mode, not a value: the arrows on it walk the header (they used to select
// Piano roll and open it), and Return picks the other view.
TEST(DrumMachineGridTest, RightOnTheViewSwitchStepsAlongTheHeaderAndOnlyReturnOpensThePianoRoll) {
    DrumFixture f;
    f.grid.setComponentID("drumMachineGrid");
    int pianoRollRequests = 0;
    f.grid.onPianoRollRequested = [&](synth::ClipId) { ++pianoRollRequests; };
    HeaderWalk walk(f);
    ASSERT_TRUE(walk.press(true)); // Clips
    ASSERT_TRUE(walk.press(true));
    ASSERT_EQ(walk.visited.strings.getLast(), "drumViewSwitch");
    auto& sw = f.grid.getViewSwitch();
    for (const auto code : {juce::KeyPress::rightKey, juce::KeyPress::leftKey, juce::KeyPress::downKey,
                            juce::KeyPress::upKey, juce::KeyPress::endKey}) {
        EXPECT_FALSE(sw.keyPressed(juce::KeyPress(code))) << "the switch leaves the arrows to the header";
        EXPECT_EQ(sw.getSelectedIndex(), 0);
    }
    EXPECT_EQ(pianoRollRequests, 0);
    ASSERT_TRUE(walk.arrow(true)) << "the arrow the switch left steps to the next stop";
    EXPECT_EQ(walk.visited.strings.getLast(), "drumPlayClip");
    EXPECT_TRUE(sw.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_EQ(pianoRollRequests, 1) << "Return on the switch opens the piano roll";
    EXPECT_FALSE(sw.keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space stays the transport's";
}

TEST(DrumMachineGridTest, LeftFromAHeaderStopStepsBackAndShiftedArrowsAreNotTheHeadersKeys) {
    DrumFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < 3; ++i)
        ASSERT_TRUE(walk.press(true)); // view switch, Play clip, Show all (skipped when greyed: then Steps per bar)
    const auto at = walk.visited.strings.getLast();
    ASSERT_TRUE(walk.arrow(false));
    EXPECT_NE(walk.visited.strings.getLast(), at);
    EXPECT_EQ(walk.visited.strings.getLast(), kHeaderOrder[kHeaderOrder.indexOf(at) - 1]);
    EXPECT_FALSE(walk.arrow(true, juce::ModifierKeys::shiftModifier)) << "Shift+arrow is another action's chord";
}

TEST(DrumMachineGridTest, ShiftTabAfterAFullWalkGoesBackIntoTheHeader) {
    DrumFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < kHeaderOrder.size(); ++i)
        ASSERT_TRUE(walk.press(true));
    ASSERT_EQ(walk.focused, &f.grid);
    EXPECT_TRUE(walk.press(false)) << "Shift+Tab undoes the last Tab, it does not leave";
    EXPECT_EQ(walk.visited.strings.getLast(), "drumIdeas");
}

TEST(DrumMachineGridTest, ShiftTabFromTheGridWalksTheHeaderBackwards) {
    DrumFixture f;
    f.grid.setComponentID("drumMachineGrid");
    HeaderWalk walk(f);
    for (int i = 0; i < kHeaderOrder.size(); ++i)
        ASSERT_TRUE(walk.press(false));
    juce::StringArray backwards;
    for (int i = kHeaderOrder.size() - 2; i >= 0; --i)
        backwards.add(kHeaderOrder[i]);
    backwards.add("drumMachineGrid");
    EXPECT_EQ(walk.visited, backwards);
    EXPECT_FALSE(walk.press(false));
}

TEST(DrumMachineGridTest, EveryHeaderStopHasANameAndATooltip) {
    DrumFixture f;
    const auto stops = f.grid.getTabWalk().getStops();
    ASSERT_EQ((int)stops.size(), kHeaderOrder.size() - 1) << "the grid is the walk's last entry";
    for (auto* stop : stops) {
        SCOPED_TRACE(stop->getComponentID().toStdString());
        EXPECT_TRUE(stop->getTitle().isNotEmpty());
        auto* tip = dynamic_cast<juce::TooltipClient*>(stop);
        ASSERT_NE(tip, nullptr);
        EXPECT_TRUE(tip->getTooltip().isNotEmpty());
    }
    auto* play = stops[2];
    EXPECT_TRUE(dynamic_cast<juce::TooltipClient*>(play)->getTooltip().contains("Space")) << "names its shortcut";
}

TEST(DrumMachineGridTest, ReturnAndDeleteOnAFocusedHeaderControlDoNotEditTheGrid) {
    DrumFixture f;
    f.grid.setFocusCell({f.grid.rowOfPitch(38), 3});
    ASSERT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    ASSERT_EQ(f.c().notes.size(), 1u);
    HeaderWalk walk(f);
    ASSERT_TRUE(walk.press(true)); // on the view switch
    EXPECT_FALSE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::deleteKey)));
    EXPECT_EQ(f.c().notes.size(), 1u) << "the focus cell's hit is untouched";
}

TEST(DrumMachineGridTest, OpeningAClipOrLosingFocusStartsTheWalkAgain) {
    DrumFixture f;
    HeaderWalk walk(f);
    for (int i = 0; i < kHeaderOrder.size(); ++i)
        ASSERT_TRUE(walk.press(true));
    f.grid.openClip(f.clip);
    EXPECT_TRUE(walk.press(true)) << "a newly opened clip's first Tab enters the header";
    for (int i = 1; i < kHeaderOrder.size(); ++i)
        ASSERT_TRUE(walk.press(true));
    ASSERT_EQ(walk.focused, &f.grid) << "a full walk again";
    f.grid.focusLost(juce::Component::focusChangedDirectly);
    EXPECT_TRUE(walk.press(true)) << "coming back to the grid, the first Tab enters the header";
}

TEST(DrumMachineGridTest, AHitGrowsInAndShrinksOutThenLandsWhenAnimationIsOffScreen) {
    DrumFixture f;
    f.click(36, 1);
    EXPECT_FALSE(f.grid.isHitMotionActive(f.grid.rowOfPitch(36), 1)) << "off screen the final state lands at once";
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(true);
    f.click(36, 2);
    EXPECT_TRUE(f.grid.isHitMotionActive(f.grid.rowOfPitch(36), 2));
    f.grid.finishMotionsForTest();
    EXPECT_FALSE(f.grid.isHitMotionActive(f.grid.rowOfPitch(36), 2));
    synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
}

TEST(DrumMachineGridTest, PaintsAHitAtItsVelocityHeight) {
    DrumFixture f;
    f.doc.addNote(f.clip, [] {
        auto n = makeNote(0.0, 36, 0.25);
        n.velocity = 64;
        return n;
    }());
    f.grid.refreshFromDoc();
    juce::Image image(juce::Image::ARGB, f.grid.getWidth(), f.grid.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    f.grid.paintEntireComponent(g, false);
    const auto cell = f.grid.cellBounds(f.grid.rowOfPitch(36), 0);
    const auto laneColour = synth::ui::defaultDrumLanes().front().colour;
    const auto bottom = image.getPixelAt(cell.getCentreX(), cell.getBottom() - 3);
    const auto top = image.getPixelAt(cell.getCentreX(), cell.getY() + 3);
    EXPECT_EQ(bottom.getRed(), laneColour.getRed()) << "the lower half is filled";
    EXPECT_NE(top.getRed(), laneColour.getRed()) << "a velocity near half leaves the top empty";
}

TEST(DrumMachineGridTest, EveryOtherBeatGroupOfEmptyCellsIsShaded) {
    DrumFixture f;
    juce::Image image(juce::Image::ARGB, f.grid.getWidth(), f.grid.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    f.grid.paintEntireComponent(g, false);
    const int row = f.grid.rowOfPitch(36);
    const auto pixel = [&](int step) {
        const auto cell = f.grid.cellBounds(row, step);
        return image.getPixelAt(cell.getCentreX(), cell.getCentreY());
    };
    const auto shade = [&](int step) { return pixel(step).getBrightness(); };
    // 16 steps in a 4/4 bar: a beat group is four cells, and beats 2 and 4 are the shaded ones.
    EXPECT_FLOAT_EQ(shade(0), shade(3));
    EXPECT_GT(shade(4), shade(0)) << "beat 2 is a different shade from beat 1";
    EXPECT_FLOAT_EQ(shade(4), shade(7));
    EXPECT_FLOAT_EQ(shade(0), shade(8));
    EXPECT_FLOAT_EQ(shade(4), shade(12));
    const auto& colors = synth::theme::themeOf(f.grid).colors;
    const auto expected = colors.surface.overlaidWith(colors.textPrimary.withAlpha(0.03f));
    EXPECT_NEAR(pixel(4).getRed(), expected.getRed(), 1) << "the shade is text-primary at 3% over the cell";
    EXPECT_NEAR(pixel(4).getGreen(), expected.getGreen(), 1);
    EXPECT_NEAR(pixel(4).getBlue(), expected.getBlue(), 1);
    EXPECT_NEAR(pixel(0).getRed(), colors.surface.getRed(), 1);
}

//==============================================================================
// Hosted in the timeline panel.

namespace {
struct DrumKitHost : AuditionRecordingHost {
    synth::TrackId drumTrack;
    bool drumKitRows(synth::TrackId t, synth::ui::KitRows*) const override { return t == drumTrack; }
};

struct PanelFixture {
    TimelineDoc doc;
    AppUndoManager undo;
    DrumKitHost host;
    synth::ui::TimelinePanelComponent panel;
    synth::TrackId drums, keys;
    ClipId drumClip, keyClip;

    PanelFixture() {
        synth::ui::FadeVisibility::setAnimateOffScreenForTest(false);
        panel.setSize(1200, 360);
        panel.getViewState().pixelsPerBeat = 40.0;
        panel.setTimelineDoc(&doc);
        panel.setUndoManager(&undo);
        panel.setTrackHeaderHost(&host);
        drums = doc.addTrack(TrackKind::Midi, "Drums");
        keys = doc.addTrack(TrackKind::Midi, "Keys");
        host.drumTrack = drums;
        drumClip = doc.addClip(drums, 0.0, 8.0, "Beat 1");
        keyClip = doc.addClip(keys, 0.0, 8.0, "Chords");
        panel.resized();
    }
    ~PanelFixture() { panel.setTrackHeaderHost(nullptr); }

    void doubleClick(ClipId id) {
        auto& lane = panel.getClipLaneArea();
        const auto p = centreOf(lane.getClipRect(id));
        lane.mouseDoubleClick(leftClick(lane, p));
    }
};

synth::ui::CardSegmentedSwitch* rollViewSwitch(synth::ui::TimelinePanelComponent& panel) {
    auto* found = panel.getPianoRoll().findChildWithID("pianoRollViewSwitch");
    return dynamic_cast<synth::ui::CardSegmentedSwitch*>(found);
}
} // namespace

TEST(DrumMachinePanelTest, DoubleClickOnADrumKitClipOpensTheGridAndOtherTracksOpenTheRoll) {
    PanelFixture f;
    f.doubleClick(f.drumClip);
    EXPECT_TRUE(f.panel.getDrumMachine().isOpen());
    EXPECT_FALSE(f.panel.isPianoRollOpen());
    EXPECT_TRUE(f.panel.clipEditorOpen());
    f.panel.closeDrumMachine();
    EXPECT_FALSE(f.panel.clipEditorOpen());

    f.doubleClick(f.keyClip);
    EXPECT_TRUE(f.panel.isPianoRollOpen());
    EXPECT_FALSE(f.panel.getDrumMachine().isOpen());
}

TEST(DrumMachinePanelTest, OpeningTheGridSetsTheRulerMappingAndTheToolbarCarve) {
    PanelFixture f;
    const auto closedTop = f.panel.getClipLaneArea().getBounds().getY();
    f.panel.openDrumMachine(f.drumClip);
    auto& grid = f.panel.getDrumMachine();
    EXPECT_LT(grid.getBounds().getY(), closedTop) << "the grid starts above the ruler: its toolbar is the top row";
    EXPECT_GE(grid.canvasTop(), DrumMachineComponent::kToolbarHeight);
    EXPECT_EQ(grid.getBounds().getBottom(), f.panel.getClipLaneArea().getBounds().getBottom());
    EXPECT_EQ(DrumMachineComponent::kToolbarHeight, PianoRollComponent::kToolbarHeight);
    f.panel.closeDrumMachine();
    EXPECT_FALSE(f.panel.getDrumMachine().isOpen());
}

TEST(DrumMachinePanelTest, SwitchingToPianoRollAndBackKeepsTheSameClip) {
    PanelFixture f;
    f.panel.openDrumMachine(f.drumClip);
    f.panel.getDrumMachine().onPianoRollRequested(f.drumClip);
    EXPECT_FALSE(f.panel.getDrumMachine().isOpen());
    ASSERT_TRUE(f.panel.isPianoRollOpen());
    EXPECT_EQ(f.panel.getPianoRoll().getClipId(), f.drumClip);

    auto* sw = rollViewSwitch(f.panel);
    ASSERT_NE(sw, nullptr);
    EXPECT_TRUE(sw->isVisible()) << "the roll shows the same switch on a Drum Kit track";
    EXPECT_EQ(sw->getSelectedIndex(), 1) << "with Piano roll lit";
    EXPECT_TRUE(sw->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(f.panel.isPianoRollOpen());
    ASSERT_TRUE(f.panel.getDrumMachine().isOpen());
    EXPECT_EQ(f.panel.getDrumMachine().getClipId(), f.drumClip);
    EXPECT_EQ(f.panel.getDrumMachine().getViewSwitch().getSelectedIndex(), 0);

    f.panel.getDrumMachine().getViewSwitch().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
    ASSERT_TRUE(f.panel.isPianoRollOpen());
    EXPECT_EQ(rollViewSwitch(f.panel)->getSelectedIndex(), 1) << "every open lights Piano roll again";
}

// A drum header too narrow to give the clip name the Clips chip's width puts its switch where the roll has that chip;
// there the roll keeps the switch just after Clips.
TEST(DrumMachinePanelTest, TheViewSwitchSitsInTheSameSpotInBothViews) {
    std::set<int> sharedSpots;
    for (int width = 800; width <= 1700; width += 20) {
        for (const bool rollFirst : {false, true}) {
            PanelFixture f;
            f.panel.setSize(width, 360);
            auto& roll = f.panel.getPianoRoll();
            auto& grid = f.panel.getDrumMachine();
            const auto inPanel = [&](juce::Component& c) { return f.panel.getLocalArea(&c, c.getLocalBounds()); };
            juce::Rectangle<int> inRoll, inGrid;
            int afterClips = 0;
            const auto readRoll = [&] {
                inRoll = inPanel(*rollViewSwitch(f.panel));
                afterClips = f.panel.getLocalPoint(&roll, juce::Point<int>(64, 0)).x;
            };
            if (rollFirst) {
                f.panel.openPianoRoll(f.drumClip);
                readRoll();
                f.panel.closePianoRoll();
                f.panel.openDrumMachine(f.drumClip);
                inGrid = inPanel(grid.getViewSwitch());
            } else {
                f.panel.openDrumMachine(f.drumClip);
                inGrid = inPanel(grid.getViewSwitch());
                grid.getViewSwitch().keyPressed(juce::KeyPress(juce::KeyPress::returnKey));
                ASSERT_TRUE(roll.isOpen());
                readRoll();
            }
            ASSERT_EQ(inGrid.getWidth(), 184);
            EXPECT_EQ(inRoll, inGrid.withX(std::max(inGrid.getX(), afterClips)))
                << "panel width " << width << (rollFirst ? ", roll opened first" : "");
            if (inGrid.getX() >= afterClips)
                sharedSpots.insert(inGrid.getX());
        }
    }
    EXPECT_GT(sharedSpots.size(), 2u) << "the sweep covers widths where the switch's x follows the toolbar's width";
}

TEST(DrumMachinePanelTest, ANarrowRollHeaderMovesTheSwitchLeftRatherThanClippingTheValueBox) {
    PanelFixture f;
    auto& roll = f.panel.getPianoRoll();
    f.panel.openPianoRoll(f.drumClip);
    const int trackColumn = f.panel.getWidth() - roll.getWidth();
    f.panel.setSize(trackColumn + 764, 360); // the narrowest roll header that holds every control
    const auto sw = rollViewSwitch(f.panel)->getBounds();
    EXPECT_GE(sw.getX(), roll.getBackButtonBounds().getRight());
    EXPECT_LT(sw.getRight(), roll.getQuantiseButtonBounds().getX());
    auto* humanize = roll.getHeaderChipButtonForTest(PianoRollComponent::HeaderButtonId::Humanize);
    EXPECT_EQ(humanize->getWidth(), 60) << "the controls after the switch keep their room";
}

TEST(DrumMachinePanelTest, ArrowsOnTheRollsViewSwitchWalkTheHeaderAndNeverSwitchViews) {
    PanelFixture f;
    f.panel.openPianoRoll(f.drumClip);
    auto& roll = f.panel.getPianoRoll();
    auto* sw = rollViewSwitch(f.panel);
    juce::Component* focused = &roll;
    roll.getTabWalk().setFocusHooksForTest({[&] { return focused; }, [&](juce::Component& to) { focused = &to; }});
    const auto tab = juce::KeyPress(juce::KeyPress::tabKey);
    ASSERT_TRUE(roll.getTabWalk().keyPressed(tab, &roll));
    ASSERT_TRUE(roll.getTabWalk().keyPressed(tab, &roll));
    ASSERT_EQ(focused, sw) << "Clips, then the view switch";

    EXPECT_FALSE(sw->keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_TRUE(roll.getTabWalk().keyPressed(juce::KeyPress(juce::KeyPress::rightKey), &roll));
    EXPECT_NE(focused, sw) << "Right stepped to the next header control";
    EXPECT_TRUE(roll.getTabWalk().keyPressed(juce::KeyPress(juce::KeyPress::leftKey), &roll));
    EXPECT_EQ(focused, sw);
    EXPECT_EQ(sw->getSelectedIndex(), 1);
    EXPECT_FALSE(sw->keyPressed(juce::KeyPress(juce::KeyPress::spaceKey))) << "Space stays the transport's";
    EXPECT_TRUE(roll.isOpen());
    EXPECT_FALSE(f.panel.getDrumMachine().isOpen());
}

TEST(DrumMachinePanelTest, ThePianoRollOnAnotherTrackHasNoViewSwitch) {
    PanelFixture f;
    f.panel.openPianoRoll(f.drumClip);
    f.panel.closePianoRoll();
    f.panel.openPianoRoll(f.keyClip);
    auto* sw = rollViewSwitch(f.panel);
    ASSERT_NE(sw, nullptr);
    EXPECT_FALSE(sw->isVisible());
}

TEST(DrumMachinePanelTest, AuditionRoutesToTheClipsTrack) {
    PanelFixture f;
    f.panel.openDrumMachine(f.drumClip);
    f.panel.getDrumMachine().onAuditionNote(36, 0.8f, true);
    f.panel.getDrumMachine().onAuditionNote(36, 0.8f, false);
    ASSERT_EQ(f.host.onCalls().size(), 1u);
    EXPECT_EQ(f.host.onCalls()[0].track, f.drums);
    EXPECT_EQ(f.host.offCalls().size(), 1u);
}

TEST(DrumMachinePanelTest, DeletingTheClipClosesTheGrid) {
    PanelFixture f;
    f.panel.openDrumMachine(f.drumClip);
    ASSERT_TRUE(f.doc.removeClip(f.drumClip));
    f.panel.getDrumMachine().refreshFromDoc();
    EXPECT_FALSE(f.panel.getDrumMachine().isOpen());
    EXPECT_FALSE(f.panel.clipEditorOpen());
}

//==============================================================================
// The clip settings the grid edits.

namespace {
synth::MidiNote noteAt(double beat, int pitch) {
    synth::MidiNote n;
    n.startBeat = beat;
    n.pitch = pitch;
    n.lengthBeats = 0.25;
    return n;
}

std::vector<int> snapshotPitches(const TimelineDoc& doc) {
    auto snapshot = synth::TimelineSnapshot::buildFrom(doc);
    std::vector<int> pitches;
    for (const auto& e : snapshot->notes)
        pitches.push_back(e.pitch);
    std::sort(pitches.begin(), pitches.end());
    return pitches;
}
} // namespace

TEST(ClipDrumSettingsTest, DefaultsAreOmittedFromTheFile) {
    TimelineDoc doc;
    const auto clip = doc.addClip(doc.addTrack(TrackKind::Midi, "Drums"), 0.0, 4.0, "Beat");
    const auto text = juce::JSON::toString(doc.toVar());
    EXPECT_FALSE(text.contains("stepsPerBar"));
    EXPECT_FALSE(text.contains("mutedPitches"));
    EXPECT_FALSE(text.contains("soloPitches"));
    EXPECT_EQ(doc.getClip(clip)->stepsPerBar, 16);
}

TEST(ClipDrumSettingsTest, SettingsRoundTripThroughToVarAndFromVar) {
    TimelineDoc doc;
    const auto clip = doc.addClip(doc.addTrack(TrackKind::Midi, "Drums"), 0.0, 4.0, "Beat");
    ASSERT_TRUE(doc.setClipStepsPerBar(clip, 32));
    ASSERT_TRUE(doc.setClipPitchMuted(clip, 42, true));
    ASSERT_TRUE(doc.setClipPitchMuted(clip, 38, true));
    ASSERT_TRUE(doc.setClipPitchSoloed(clip, 36, true));

    TimelineDoc loaded;
    ASSERT_TRUE(loaded.fromVar(doc.toVar()));
    const auto* c = loaded.getClip(clip);
    ASSERT_NE(c, nullptr);
    EXPECT_EQ(c->stepsPerBar, 32);
    EXPECT_EQ(c->mutedPitches, (std::vector<int>{38, 42})) << "kept sorted";
    EXPECT_EQ(c->soloPitches, (std::vector<int>{36}));
}

TEST(ClipDrumSettingsTest, InvalidValuesAreRejected) {
    TimelineDoc doc;
    const auto clip = doc.addClip(doc.addTrack(TrackKind::Midi, "Drums"), 0.0, 4.0, "Beat");
    EXPECT_FALSE(doc.setClipStepsPerBar(clip, 12));
    EXPECT_FALSE(doc.setClipPitchMuted(clip, 200, true));
    EXPECT_EQ(doc.getClip(clip)->stepsPerBar, 16);
    EXPECT_TRUE(doc.getClip(clip)->mutedPitches.empty());
}

TEST(ClipDrumSettingsTest, DuplicateAndSplitCarryTheSettings) {
    TimelineDoc doc;
    const auto clip = doc.addClip(doc.addTrack(TrackKind::Midi, "Drums"), 0.0, 8.0, "Beat");
    ASSERT_TRUE(doc.setClipStepsPerBar(clip, 8));
    ASSERT_TRUE(doc.setClipPitchMuted(clip, 42, true));
    ASSERT_TRUE(doc.setClipPitchSoloed(clip, 36, true));

    const auto copy = doc.duplicateClip(clip);
    ASSERT_TRUE(copy.isValid());
    EXPECT_EQ(doc.getClip(copy)->stepsPerBar, 8);
    EXPECT_EQ(doc.getClip(copy)->mutedPitches, (std::vector<int>{42}));
    EXPECT_EQ(doc.getClip(copy)->soloPitches, (std::vector<int>{36}));

    const auto halves = doc.splitClip(clip, 4.0);
    ASSERT_TRUE(halves.second.isValid());
    EXPECT_EQ(doc.getClip(halves.second)->stepsPerBar, 8);
    EXPECT_EQ(doc.getClip(halves.second)->mutedPitches, (std::vector<int>{42}));
    EXPECT_EQ(doc.getClip(halves.second)->soloPitches, (std::vector<int>{36}));
}

TEST(ClipDrumSettingsTest, SnapshotSkipsMutedPitchesWithoutTouchingTheNoteFlag) {
    TimelineDoc doc;
    const auto clip = doc.addClip(doc.addTrack(TrackKind::Midi, "Drums"), 0.0, 4.0, "Beat");
    doc.addNote(clip, noteAt(0.0, 36));
    doc.addNote(clip, noteAt(0.5, 42));
    ASSERT_TRUE(doc.setClipPitchMuted(clip, 42, true));

    EXPECT_EQ(snapshotPitches(doc), (std::vector<int>{36}));
    for (const auto& n : doc.getClip(clip)->notes)
        EXPECT_FALSE(n.muted) << "a drum mute never writes the piano roll's note mute";
}

TEST(ClipDrumSettingsTest, SoloLimitsThePlayingPitchesToTheSoloedOnes) {
    TimelineDoc doc;
    const auto clip = doc.addClip(doc.addTrack(TrackKind::Midi, "Drums"), 0.0, 4.0, "Beat");
    doc.addNote(clip, noteAt(0.0, 36));
    doc.addNote(clip, noteAt(0.5, 38));
    doc.addNote(clip, noteAt(1.0, 42));
    ASSERT_TRUE(doc.setClipPitchSoloed(clip, 38, true));
    EXPECT_EQ(snapshotPitches(doc), (std::vector<int>{38}));

    ASSERT_TRUE(doc.setClipPitchSoloed(clip, 38, false));
    EXPECT_EQ(snapshotPitches(doc), (std::vector<int>{36, 38, 42})) << "no solo means everything plays";
}

// Layout-overlap guard (touching counts as a collision): each header caption's words end exactly the design
// system's caption gap (theme.metrics.captionGap) before the control it names (rings paint inside a control's bounds,
// so its bounds edge is its visible edge), and each caption starts two spacing units after the control before it, so
// the groups are evenly spaced. At narrow and wide widths, in every built-in theme, at the normal type size and at 1.5
// times it; the words fit inside their rect. Before the fix the group spacing was a 4 px pad (5 with a stray pixel in
// the caption rect), no wider than a caption's own gap.
TEST(DrumMachineHeaderTest, EveryCaptionKeepsTheTokenGapBeforeItsControlAndGroupsAreEvenlySpaced) {
    juce::MessageManager::getInstance();
    for (const float scale : {1.0f, 1.5f}) {
        for (auto theme : synth::theme::builtInThemes()) {
            theme.type.value *= scale;
            synth::theme::AppLookAndFeel laf;
            laf.applyTheme(theme);
            const int gap = theme.metrics.captionGap;
            for (const int width : {640, 900, 1400}) {
                DrumFixture f;
                f.grid.setLookAndFeel(&laf);
                f.grid.setSize(width, 320);
                const auto captions = f.grid.headerCaptionsForTest();
                const juce::Rectangle<int> controls[] = {f.grid.getStepsCombo().getBounds(),
                                                         f.grid.getSwingField().getBounds(),
                                                         f.grid.getHumaniseField().getBounds()};
                int shown = 0;
                for (size_t i = 0; i < captions.size(); ++i) {
                    if (captions[i].rect.isEmpty())
                        continue;
                    ++shown;
                    const auto what = captions[i].text.toStdString() + " at width " + std::to_string(width) +
                                      " scale " + std::to_string(scale) + " theme " + theme.name.toStdString();
                    EXPECT_EQ(controls[i].getX() - captions[i].textRight, gap) << what;
                    EXPECT_GE(captions[i].textLeft, captions[i].rect.getX()) << what << ": text fits its rect";
                    // The group before: with room (900 px and wider at the normal type size) Swing and Humanise
                    // start two gaps after the control ahead of them; a narrower header shrinks the gap instead.
                    if (i > 0 && width >= 900 && scale == 1.0f)
                        EXPECT_EQ(captions[i].textLeft - controls[i - 1].getRight(), 2 * theme.metrics.spacingUnit)
                            << what << ": group gap";
                }
                if (width == 1400 && scale == 1.0f)
                    EXPECT_EQ(shown, 3) << "all three captions show at a wide window";
                f.grid.setLookAndFeel(nullptr);
            }
        }
    }
}

// Stale-layout guard (kind layout-stale-after-theme-switch): the header's caption and field widths are measured with
// the theme's type size, so a live switch from one built-in theme to every other must lay them out again: each
// caption's words still fit their rect and end the token gap before their control, as after a fresh start there.
TEST(DrumMachineHeaderTest, ASwitchToAnyOtherThemeLaysTheCaptionsOutAgain) {
    juce::MessageManager::getInstance();
    for (const auto& from : synth::theme::builtInThemes()) {
        for (const auto& to : synth::theme::builtInThemes()) {
            synth::theme::AppLookAndFeel laf;
            laf.applyTheme(from);
            DrumFixture f;
            f.grid.setLookAndFeel(&laf);
            f.grid.setSize(1400, 320);
            laf.applyTheme(to);
            f.grid.sendLookAndFeelChange();
            const auto captions = f.grid.headerCaptionsForTest();
            const juce::Rectangle<int> controls[] = {f.grid.getStepsCombo().getBounds(),
                                                     f.grid.getSwingField().getBounds(),
                                                     f.grid.getHumaniseField().getBounds()};
            for (size_t i = 0; i < captions.size(); ++i) {
                const auto what = captions[i].text.toStdString() + " after " + from.name.toStdString() + " to " +
                                  to.name.toStdString();
                ASSERT_FALSE(captions[i].rect.isEmpty()) << what;
                EXPECT_GE(captions[i].textLeft, captions[i].rect.getX()) << what << ": text fits its rect";
                EXPECT_EQ(controls[i].getX() - captions[i].textRight, to.metrics.captionGap) << what;
            }
            f.grid.setLookAndFeel(nullptr);
        }
    }
}

// Platform-font guard: the captions use the system's own monospaced face where no theme face resolves, and some are a
// fifth wider (Windows). With larger type standing in for them, an 800 px header still keeps every field and the Ideas
// button: the first caption shortens to "Steps" to make the room, and keeps its full wording in a wide header.
TEST(DrumMachineHeaderTest, WiderFontsShortenTheStepsCaptionBeforeAnyFieldIsLost) {
    juce::MessageManager::getInstance();
    for (auto theme : synth::theme::builtInThemes()) {
        theme.type.value *= 1.1f;
        synth::theme::AppLookAndFeel laf;
        laf.applyTheme(theme);
        DrumFixture f;
        f.grid.setLookAndFeel(&laf);
        f.grid.setSize(800, 320);
        const auto what = theme.name.toStdString();
        EXPECT_GE(f.grid.getSwingField().getWidth(), 18) << what;
        EXPECT_GE(f.grid.getHumaniseField().getWidth(), 18) << what;
        EXPECT_GE(f.grid.getIdeasButton().getWidth(), 18) << what;
        EXPECT_LE(f.grid.getIdeasButton().getRight(), 800) << what;
        EXPECT_EQ(f.grid.headerCaptionsForTest().front().text, "Steps") << what;
        f.grid.setSize(1400, 320);
        EXPECT_EQ(f.grid.headerCaptionsForTest().front().text, "Steps per bar") << what;
        f.grid.setLookAndFeel(nullptr);
    }
}

// Layout-overlap guard for a header too narrow for its full spacing (a wide font, as on Windows, or a small window):
// the group gaps give way before any field is dropped. Every gap between groups is 12, the caption gap or the 4 px
// pad; and a toolbar that has had to drop Humanise or the Ideas button while Swing still shows has already
// squeezed its gaps to the 4 px floor.
TEST(DrumMachineHeaderTest, NarrowHeaderShrinksItsGroupGapsBeforeAnyFieldIsDropped) {
    juce::MessageManager::getInstance();
    constexpr int kFloorGap = 4;
    for (const float scale : {1.0f, 1.5f, 2.0f}) {
        auto theme = synth::theme::builtInThemes().front();
        theme.type.value *= scale;
        synth::theme::AppLookAndFeel laf;
        laf.applyTheme(theme);
        DrumFixture f;
        f.grid.setLookAndFeel(&laf);
        int squeezed = 0;
        for (int width = 560; width <= 1100; ++width) {
            f.grid.setSize(width, 320);
            const auto captions = f.grid.headerCaptionsForTest();
            const juce::Rectangle<int> controls[] = {f.grid.getStepsCombo().getBounds(),
                                                     f.grid.getSwingField().getBounds(),
                                                     f.grid.getHumaniseField().getBounds()};
            const auto what = "width " + std::to_string(width) + " scale " + std::to_string(scale);
            for (size_t i = 1; i < captions.size(); ++i) {
                if (captions[i].rect.isEmpty())
                    continue;
                const int gap = captions[i].textLeft - controls[i - 1].getRight();
                EXPECT_TRUE(gap == 2 * theme.metrics.spacingUnit || gap == theme.metrics.captionGap || gap == kFloorGap)
                    << what << ": gap " << gap;
                if (captions[2].rect.isEmpty() || f.grid.getIdeasButton().getBounds().isEmpty()) {
                    EXPECT_EQ(gap, kFloorGap) << what << ": a field was dropped while a gap could still shrink";
                    ++squeezed;
                }
            }
        }
        EXPECT_GT(squeezed, 0) << "scale " << scale << ": the sweep reaches a header too narrow for its groups";
        f.grid.setLookAndFeel(nullptr);
    }
}

// Regression test for FRO2559: Return on the view switch changed the view and moved focus to the clips or the notes.
TEST(DrumMachinePanelTest, ReturnOnTheViewSwitchKeepsFocusOnTheOtherViewsSwitch) {
    PanelFixture f;
    f.panel.openDrumMachine(f.drumClip);
    auto& grid = f.panel.getDrumMachine();
    auto& roll = f.panel.getPianoRoll();
    juce::Component* focused = nullptr;
    const synth::ui::EditorTabWalk::FocusHooks hooks{[&] { return focused; },
                                                     [&](juce::Component& to) { focused = &to; }};
    grid.getTabWalk().setFocusHooksForTest(hooks);
    roll.getTabWalk().setFocusHooksForTest(hooks);
    focused = &grid.getViewSwitch();
    const auto enter = juce::KeyPress(juce::KeyPress::returnKey);

    ASSERT_TRUE(grid.getViewSwitch().keyPressed(enter));
    auto* sw = rollViewSwitch(f.panel);
    ASSERT_TRUE(roll.isOpen());
    EXPECT_EQ(focused, sw);

    ASSERT_TRUE(sw->keyPressed(enter));
    ASSERT_TRUE(grid.isOpen());
    EXPECT_EQ(focused, &grid.getViewSwitch());
}

// Both views of a clip start with the same Clips chip, and Return on the drum one goes back to the clips.
TEST(DrumMachinePanelTest, BothViewsStartWithTheSameClipsChipAndTheDrumOneClosesTheEditor) {
    PanelFixture f;
    f.panel.openPianoRoll(f.drumClip);
    const auto inRoll = f.panel.getPianoRoll().getBackButtonBounds();
    f.panel.closePianoRoll();
    f.panel.openDrumMachine(f.drumClip);
    auto* back = dynamic_cast<synth::ui::ClipsBackButton*>(f.panel.getDrumMachine().findChildWithID("drumBackChip"));
    ASSERT_NE(back, nullptr);
    EXPECT_EQ(back->getBounds(), inRoll);
    EXPECT_EQ(back->getTitle(), "Back to clips");
    EXPECT_TRUE(back->keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    EXPECT_FALSE(f.panel.clipEditorOpen());
}
