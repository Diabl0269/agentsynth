// The drum machine's grid box offers straight, triplet and dotted steps, like the timeline's Snap: where the cells and
// their hits sit, the pick by popup and by keyboard, clips with an older bar-divided grid, and the ideas that need a
// straight grid.

#include "../../TestWait.h"
#include "DrumMachineGrooveFixture.h"
#include "Modules/Envelope/NoteLength.h"
#include "ShortcutManager/ShortcutManager.h"
#include "Transport/TransportService.h"
#include "UI/DrumMachine/DrumIdeas.h"
#include "UI/Timeline/TimelinePanelComponent/TimelinePanelComponent.h"
#include "UI/Timeline/TimelineSnapNames.h"
#include <set>

using synth::DrumStep;
using synth::NoteKind;
using synth::ui::NoteLengthBox;
using synth::ui::NoteLengthPopup;
using synth::ui::TimelineViewState;

namespace {

constexpr int kKick = 36;
constexpr double kCellInset = 2.0; // the gap a cell leaves at each edge of its step

struct StepGridFixture : drumtest::GrooveFixture {
    NoteLengthBox& box() { return grid.getStepsCombo(); }
    void pick(const char* name) {
        box().setCurrentName(name, juce::sendNotificationSync);
        grid.finishMotionsForTest();
    }
    int kickRow() { return grid.rowOfPitch(kKick); }
    void clickCell(int step) {
        const auto p = centreOf(grid.cellBounds(kickRow(), step));
        grid.mouseDown(leftClick(grid, p));
        grid.mouseUp(leftClick(grid, p));
    }
};

struct SkipPopupDesktop {
    SkipPopupDesktop() { NoteLengthPopup::setSkipDesktopForTest(true); }
    ~SkipPopupDesktop() { NoteLengthPopup::setSkipDesktopForTest(false); }
};

std::set<NoteKind> kindsOf(const juce::StringArray& names) {
    std::set<NoteKind> kinds;
    for (const auto& name : names)
        if (const auto note = synth::parseNoteLength(name))
            kinds.insert(note->kind);
    return kinds;
}

} // namespace

TEST(DrumMachineGridStepTest, SixteenthTripletsShowSixCellsABeatAndLeaveTheHitsInTime) {
    StepGridFixture f;
    f.addHits(kKick, {0, 4, 6}); // beats 0, 1 and 1.5
    f.pick("1/16T");
    EXPECT_EQ(f.grid.getStepCount(), 48) << "eight beats of six";
    ASSERT_EQ(f.c().notes.size(), 3u);
    EXPECT_DOUBLE_EQ(f.c().notes[1].startBeat, 1.0);
    EXPECT_DOUBLE_EQ(f.c().notes[2].startBeat, 1.5);
    for (const int step : {0, 6, 9})
        EXPECT_GT(f.grid.getCellVelocity(f.kickRow(), step), 0) << step;
    for (int beat = 0; beat < 8; ++beat)
        EXPECT_NEAR(f.grid.cellBounds(f.kickRow(), beat * 6).getX(), f.grid.beatToX(beat) + kCellInset, 1.0) << beat;
    f.undo.undo();
    EXPECT_FALSE(f.c().drumStep.isSet()) << "the pick is one undo step";
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineGridStepTest, DottedEighthCellsRunOnOverTheBarLineOnTheTimelinesOwnGrid) {
    StepGridFixture f;
    f.pick("1/8D");
    TimelineViewState timeline;
    timeline.snap = TimelineViewState::Snap::EighthDotted;
    timeline.snapEnabled = true;
    ASSERT_EQ(f.grid.getStepCount(), 11) << "ten whole cells and the one the clip's end cuts";
    for (int step = 0; step < 11; ++step) {
        const double beat = 0.75 * step;
        EXPECT_NEAR(timeline.snapBeat(beat, 4.0), beat, 1e-9) << "a timeline grid line";
        EXPECT_NEAR(f.grid.cellBounds(f.kickRow(), step).getX(), f.grid.beatToX(beat) + kCellInset, 1.0) << step;
    }
    EXPECT_LE(f.grid.cellBounds(f.kickRow(), 10).getRight(), f.grid.beatToX(8.0) + 1.5) << "cut at the clip's end";
}

TEST(DrumMachineGridStepTest, ClickedHitsLandOnTheirCellAndComeBackAfterASaveAndLoad) {
    for (const char* name : {"1/16T", "1/8D"}) {
        SCOPED_TRACE(name);
        StepGridFixture f;
        f.pick(name);
        const std::vector<int> steps = {1, 5, 10};
        for (const int step : steps)
            f.clickCell(step);
        ASSERT_EQ(f.c().notes.size(), steps.size());
        const double stepBeats = f.grid.getStepBeats();
        for (size_t i = 0; i < steps.size(); ++i)
            EXPECT_NEAR(f.c().notes[i].startBeat, steps[i] * stepBeats, 1e-9);

        TimelineDoc loaded;
        ASSERT_TRUE(loaded.fromVar(f.doc.toVar()));
        DrumMachineComponent reopened;
        reopened.setTimelineDoc(&loaded);
        reopened.setSize(1000, 360);
        reopened.openClip(f.clip);
        EXPECT_EQ(reopened.getStepsCombo().getText(), name);
        for (int step = 0; step < reopened.getStepCount(); ++step)
            EXPECT_EQ(reopened.getCellVelocity(reopened.rowOfPitch(kKick), step) > 0,
                      std::find(steps.begin(), steps.end(), step) != steps.end())
                << step;
    }
}

TEST(DrumMachineGridStepTest, AltShiftArrowMovesADrumsEndByTheWholeStepsNearestABar) {
    StepGridFixture f;
    ShortcutManager shortcuts;
    f.grid.setShortcutManager(&shortcuts);
    f.pick("1/8D"); // five and a third steps to a bar
    f.grid.setFocusCell({f.kickRow(), 0});
    const juce::ModifierKeys altShift(juce::ModifierKeys::altModifier | juce::ModifierKeys::shiftModifier);
    EXPECT_TRUE(f.grid.keyPressed(juce::KeyPress(juce::KeyPress::leftKey, altShift, 0)));
    EXPECT_EQ(f.grid.getRowLength(kKick), 11 - 5);
}

// Every other beat is shaded, and a triplet beat is six cells wide.
TEST(DrumMachineGridStepTest, TheBeatShadingFollowsTheBeatsOnATripletGrid) {
    StepGridFixture f;
    f.pick("1/16T");
    juce::Image image(juce::Image::ARGB, f.grid.getWidth(), f.grid.getHeight(), true, juce::SoftwareImageType());
    juce::Graphics g(image);
    f.grid.paintEntireComponent(g, false);
    const int row = f.grid.rowOfPitch(42);
    const auto colourOf = [&](int step) {
        const auto p = f.grid.cellBounds(row, step).getCentre();
        return image.getPixelAt(p.x, p.y);
    };
    EXPECT_EQ(colourOf(2), colourOf(5));
    EXPECT_NE(colourOf(5), colourOf(6)) << "beat 2 starts at the seventh cell";
    EXPECT_EQ(colourOf(6), colourOf(11));
    EXPECT_EQ(colourOf(12), colourOf(5));
}

//==============================================================================
// Clips from before the grid was a note length

TEST(DrumMachineGridStepTest, AnOldClipShowsItsGridAsTheNoteItIs) {
    StepGridFixture f;
    for (const auto& [steps, name] :
         {std::pair<int, const char*>{8, "1/8"}, {16, "1/16"}, {32, "1/32"}, {64, "1/64"}}) {
        ASSERT_TRUE(f.doc.setClipStepsPerBar(f.clip, steps));
        f.grid.refreshFromDoc();
        EXPECT_EQ(f.box().getText(), name);
    }
    EXPECT_FALSE(f.c().drumStep.isSet()) << "showing it writes nothing";
}

TEST(DrumMachineGridStepTest, AnOldGridThatIsNoNoteLengthSaysHowItDividesTheBar) {
    StepGridFixture f;
    synth::TransportService transport;
    ASSERT_TRUE(transport.setTimeSignature(7, 8));
    f.grid.setTransport(&transport);
    f.grid.refreshFromDoc();
    EXPECT_NEAR(f.grid.getStepBeats(), 3.5 / 16.0, 1e-9) << "the cells stay where they were";
    EXPECT_EQ(f.box().getTextWhenNothingSelected(), "16/bar");
    EXPECT_TRUE(f.box().getText().isEmpty()) << "no length is selected, so that text is what shows";
    EXPECT_EQ(f.box().getSelectedId(), 0);
    f.pick("1/16");
    EXPECT_NEAR(f.grid.getStepBeats(), 0.25, 1e-9);
    EXPECT_EQ(f.box().getText(), "1/16");
    f.grid.setTransport(nullptr);
}

//==============================================================================
// The box

TEST(DrumMachineGridStepTest, ThePopupPicksATripletWithTheKeyboardAlone) {
    SkipPopupDesktop skip;
    StepGridFixture f;
    EXPECT_TRUE(f.box().getWantsKeyboardFocus());
    EXPECT_TRUE(f.box().keyPressed(juce::KeyPress(juce::KeyPress::returnKey)));
    auto* popup = f.box().getPopup();
    ASSERT_NE(popup, nullptr);
    EXPECT_TRUE(popup->keyPressed(juce::KeyPress('t', juce::ModifierKeys(), 't')));
    EXPECT_EQ(popup->getKind(), NoteKind::triplet);
    const auto chips = popup->shownChips();
    ASSERT_EQ(chips.size(), 4u);
    chips[1]->triggerClick(); // what Enter does on the focused chip
    synth::test::waitUntil([&] { return f.c().drumStep.name() == "1/16T"; });
    EXPECT_EQ(f.c().drumStep.name(), "1/16T");
    EXPECT_EQ(f.box().getText(), "1/16T");
}

TEST(DrumMachineGridStepTest, LeftAndRightOnTheClosedBoxStepTheGrid) {
    StepGridFixture f;
    EXPECT_TRUE(f.box().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    synth::test::waitUntil([&] { return f.c().drumStep.name() == "1/32"; });
    EXPECT_EQ(f.c().drumStep.name(), "1/32");
    EXPECT_TRUE(f.box().keyPressed(juce::KeyPress(juce::KeyPress::leftKey)));
    synth::test::waitUntil([&] { return f.c().drumStep.name() == "1/16"; });
    EXPECT_EQ(f.c().drumStep.name(), "1/16");
}

// Sibling guard: every grid picker built on the note-length box offers the same kinds of note. One that cannot hold a
// kind says why on its greyed letter, as the curve editors do.
TEST(DrumMachineGridStepTest, TheDrumMachineAndTheTimelineSnapOfferTheSameKinds) {
    SkipPopupDesktop skip;
    synth::ui::TimelinePanelComponent panel;
    panel.setSize(1200, 360);
    const std::set<NoteKind> all = {NoteKind::straight, NoteKind::triplet, NoteKind::dotted};
    for (NoteLengthBox* box : {&panel.getSnapCombo(), &panel.getDrumMachine().getStepsCombo()}) {
        SCOPED_TRACE(box->getComponentID().toStdString());
        EXPECT_EQ(kindsOf(box->getChoices()), all);
        box->showPopup();
        ASSERT_NE(box->getPopup(), nullptr);
        for (const auto kind : all)
            EXPECT_TRUE(box->getPopup()->kindButton(kind).isEnabled());
    }
    for (const auto& name : panel.getDrumMachine().getStepsCombo().getChoices())
        EXPECT_TRUE(synth::ui::snapValueNames().contains(name)) << name << " is on both grids under one name";
}

//==============================================================================
// Ideas

TEST(DrumMachineGridStepTest, AStarterOnATripletGridGoesBackToAStraightOneInTheSameUndoStep) {
    StepGridFixture f;
    f.pick("1/16T"); // 24 cells to the bar, and still no sixteenths
    f.undo.clearUndoHistory();
    f.grid.fillWithStarter(synth::ui::drumideas::Style::House);
    EXPECT_NEAR(f.grid.getStepBeats(), 0.25, 1e-9);
    for (const auto& n : f.c().notes)
        EXPECT_NEAR(std::remainder(n.startBeat, 0.25), 0.0, 1e-9);
    f.undo.undo();
    EXPECT_EQ(f.c().drumStep.name(), "1/16T");
    EXPECT_FALSE(f.undo.canUndo());
}

TEST(DrumMachineGridStepTest, AFillChangesOnlyAGridThatCannotHoldSixteenths) {
    for (const auto& [before, after] : {std::pair<const char*, const char*>{"1/16T", "1/16"},
                                        {"1/8D", "1/16"},
                                        {"1/8", "1/16"},
                                        {"1/32T", "1/32T"},
                                        {"1/32", "1/32"}}) {
        StepGridFixture f;
        f.pick(before);
        // 1/32T cells are a twelfth of a beat: three of them make a sixteenth.
        f.grid.addFill(synth::ui::drumideas::Fill::SnareRoll, false);
        EXPECT_EQ(f.box().getText(), after) << before;
        EXPECT_FALSE(f.c().notes.empty()) << before;
    }
}

TEST(DrumMachineGridStepTest, RandomizeReachesTheCellTheClipsEndCuts) {
    StepGridFixture f;
    f.pick("1/8D");
    bool last = false;
    for (int seed = 1; seed <= 40 && !last; ++seed) {
        f.grid.randomizePattern(1.0, false, seed);
        for (const auto& n : f.c().notes) {
            EXPECT_NEAR(std::remainder(n.startBeat, 0.75), 0.0, 1e-9);
            EXPECT_LT(n.startBeat, 8.0);
            last = last || n.startBeat > 7.4;
        }
    }
    EXPECT_TRUE(last);
}
