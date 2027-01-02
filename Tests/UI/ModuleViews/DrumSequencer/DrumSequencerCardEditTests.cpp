// DrumSequencerCardEditTests.cpp -- drawing on the Drum Sequencer's card: every gesture and tool is one undo step on
// the module, undo and redo show in the open card, patterns switch, two cards share nothing, and a card can go away in
// the middle of a gesture or with its Ideas panel open. Real mouse and key events. Kinds: undo-gap,
// view-outlives-owner.
#include "../../../Modules/DrumSequencer/DrumSequencerTestSupport.h"
#include "DrumSequencerCardFixture.h"
#include "UI/DrumMachine/DrumIdeasPanel.h"
#include "UI/Graph/CardWidgets/CardStepper.h"
#include "UI/ModuleViews/StepGrid/StepGridPageStrip.h"

using namespace drumcard_test;
namespace ids = synth::drum_sequencer_ids;

TEST(DrumSequencerCard, AClickAddsAHitToTheModuleAsOneUndoStepAndUndoShowsInTheOpenCard) {
    DrumCard c;
    c.click(kSnare, 4);
    EXPECT_EQ(c.stepsOf(kSnare), (Steps{4}));
    EXPECT_EQ(c.undoSteps(), 1);

    ASSERT_TRUE(c.undo());
    EXPECT_TRUE(c.notes().empty());
    EXPECT_EQ(c.grid().getCellVelocity(c.grid().rowOfPitch(kSnare), 4), 0) << "the grid shows the undo";
    ASSERT_TRUE(c.redo());
    EXPECT_EQ(c.stepsOf(kSnare), (Steps{4}));
    EXPECT_GT(c.grid().getCellVelocity(c.grid().rowOfPitch(kSnare), 4), 0);
}

TEST(DrumSequencerCard, AStrokeAcrossStepsIsOneUndoStep) {
    DrumCard c;
    const auto from = c.cell(kKick, 0);
    auto& grid = c.grid();
    grid.mouseDown(mouseAt(grid, from, juce::ModifierKeys(kLeft)));
    for (int step = 1; step <= 5; ++step) {
        const auto to = c.cell(kKick, step);
        grid.mouseDrag(juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), to,
                                        juce::ModifierKeys(kLeft), 0, 0, 0, 0, 0, &grid, &grid,
                                        juce::Time::getCurrentTime(), from, juce::Time::getCurrentTime(), 1, true));
    }
    grid.mouseUp(mouseAt(grid, c.cell(kKick, 5), {}));
    EXPECT_EQ(c.stepsOf(kKick), (Steps{0, 1, 2, 3, 4, 5}));
    ASSERT_TRUE(c.undo());
    EXPECT_TRUE(c.notes().empty());
    EXPECT_FALSE(c.canvas.undo.canUndo());
}

TEST(DrumSequencerCard, CopyAndPasteIsOneUndoStep) {
    DrumCard c;
    c.click(kKick, 0);
    c.click(kKick, 2);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    c.click(kKick, 0, juce::ModifierKeys::commandModifier);
    c.click(kKick, 2, juce::ModifierKeys::commandModifier);
    ASSERT_TRUE(c.grid().copySelection());
    c.grid().setFocusCell({c.grid().rowOfPitch(kKick), 8});
    ASSERT_TRUE(c.grid().pasteSelection());
    EXPECT_EQ(c.stepsOf(kKick), (Steps{0, 2, 8, 10}));
    ASSERT_TRUE(c.undo());
    EXPECT_EQ(c.stepsOf(kKick), (Steps{0, 2}));
    EXPECT_FALSE(c.canvas.undo.canUndo());
}

TEST(DrumSequencerCard, AStarterFromIdeasIsOneUndoStep) {
    DrumCard c;
    c.grid().fillWithStarter(synth::ui::drumideas::Style{});
    EXPECT_FALSE(c.notes().empty());
    EXPECT_EQ(c.undoSteps(), 1);
    ASSERT_TRUE(c.undo());
    EXPECT_TRUE(c.notes().empty());
}

TEST(DrumSequencerCard, RandomizeWritesANewPatternAsOneUndoStep) {
    DrumCard c;
    c.click(kKick, 0);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    c.view().getRandomizeButton().onClick();
    EXPECT_GT(c.notes().size(), 1u);
    EXPECT_EQ(c.undoSteps(), 1);
    ASSERT_TRUE(c.undo());
    EXPECT_EQ(c.stepsOf(kKick), (Steps{0}));
    EXPECT_EQ(c.notes().size(), 1u);
}

TEST(DrumSequencerCard, MoveTurnsThePatternRoundAndAHitLeavingOneEndComesBackAtTheOther) {
    DrumCard c;
    EXPECT_FALSE(c.view().getShiftButton(-1).isEnabled());
    EXPECT_EQ(c.view().getShiftButton(-1).getTooltip(), "Add a hit first") << "a dimmed arrow says why";
    c.click(kKick, 0);
    c.click(kSnare, 4);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    ASSERT_TRUE(c.view().getShiftButton(-1).isEnabled());
    EXPECT_EQ(c.view().getShiftButton(-1).getTooltip(), "Shift pattern one step left") << "as on the Sequencer";
    EXPECT_EQ(c.view().getShiftButton(1).getTooltip(), "Shift pattern one step right");
    c.view().getShiftButton(-1).onClick();
    EXPECT_EQ(c.stepsOf(kKick), (Steps{15}));
    EXPECT_EQ(c.stepsOf(kSnare), (Steps{3}));
    EXPECT_EQ(c.undoSteps(), 1);
    c.view().getShiftButton(1).onClick();
    EXPECT_EQ(c.stepsOf(kKick), (Steps{0}));
    EXPECT_EQ(c.stepsOf(kSnare), (Steps{4}));
}

TEST(DrumSequencerCard, ADrumWithItsOwnLengthTurnsInsideThatLength) {
    DrumCard c;
    c.click(kKick, 0);
    c.click(kSnare, 0);
    ASSERT_TRUE(c.grid().changeRowLength(kSnare, -10)); // 16 to 6 steps
    c.view().getShiftButton(-1).onClick();
    EXPECT_EQ(c.stepsOf(kKick), (Steps{15}));
    EXPECT_EQ(c.stepsOf(kSnare), (Steps{5}));
}

TEST(DrumSequencerCard, APickShowsThatPatternAndIsOneUndoStep) {
    DrumCard c;
    c.click(kKick, 0);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    auto& row = c.view().getPatternRow();
    press(row, row.slotBounds(2).toFloat().getCentre());
    EXPECT_EQ(c.view().getShownPattern(), 2);
    EXPECT_FLOAT_EQ(c.get(ids::kPattern), 3.0f);
    EXPECT_EQ(c.grid().getCellVelocity(c.grid().rowOfPitch(kKick), 0), 0) << "pattern 3 is empty";
    c.click(kSnare, 1);
    EXPECT_EQ(c.stepsOf(kSnare, 2), (Steps{1}));
    EXPECT_EQ(c.stepsOf(kKick, 0), (Steps{0})) << "the first pattern is untouched";
    EXPECT_EQ(c.undoSteps(), 2) << "the pick, then the hit";
    c.undo();
    c.undo();
    EXPECT_EQ(c.view().getShownPattern(), 0);
    EXPECT_GT(c.grid().getCellVelocity(c.grid().rowOfPitch(kKick), 0), 0);
}

TEST(DrumSequencerCard, APatternChangedElsewhereKeepsTheKeyboardsPlace) {
    DrumCard c;
    c.click(kKick, 0);
    c.grid().setFocusCell({c.grid().rowOfPitch(kSnare), 7});
    const auto before = c.grid().getFocusCell();
    c.module().setPatternClip(0, drumseqtest::basicBeat());
    c.tick(1);
    EXPECT_EQ(c.grid().getCellVelocity(c.grid().rowOfPitch(kSnare), 12), 110);
    EXPECT_EQ(c.grid().getFocusCell().step, before.step);
    EXPECT_EQ(c.grid().getFocusCell().row, before.row);
}

TEST(DrumSequencerCard, StepsSetsTheLengthAndPagesAndIsOneUndoStep) {
    DrumCard c;
    auto& steps = c.view().getStepsField();
    ASSERT_TRUE(steps.onTypedValue != nullptr);
    steps.onTypedValue("40");
    EXPECT_DOUBLE_EQ(c.module().getPattern(0).clip.lengthBeats, 10.0);
    EXPECT_EQ(c.grid().getPageCount(), 3);
    EXPECT_TRUE(c.view().getPageStrip().isVisible());
    EXPECT_EQ(c.undoSteps(), 1);
    c.grid().showPage(2);
    c.click(kKick, 33);
    EXPECT_EQ(c.stepsOf(kKick), (Steps{33}));
    c.undo();
    c.undo();
    EXPECT_EQ(c.grid().getPageCount(), 1);
    EXPECT_EQ(c.grid().getPage(), 0) << "the page is one the pattern has";
}

TEST(DrumSequencerCard, AStepsDragKeepsItsValueThroughARefreshAndSetsTheLengthOnRelease) {
    DrumCard c;
    c.click(kKick, 0);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    auto& steps = c.view().getStepsField();
    steps.onGestureBegin();
    steps.setValue(24);
    steps.onStep(8);
    c.module().setPatternClip(0, drumseqtest::basicBeat()); // anything that refreshes the card's fields
    c.tick(1);
    EXPECT_EQ(steps.getValue(), 24);
    steps.onGestureEnd();
    EXPECT_DOUBLE_EQ(c.module().getPattern(0).clip.lengthBeats, 6.0);
    EXPECT_EQ(c.undoSteps(), 1);
}

TEST(DrumSequencerCard, APatternThatChangesUnderAFieldsDragNeitherTakesItsLengthNorLosesAnUndoStep) {
    DrumCard c;
    c.canvas.undo.getUndoManager().clearUndoHistory();
    auto& steps = c.view().getStepsField();
    steps.onGestureBegin();
    steps.setValue(24);
    steps.onStep(8);
    c.set(ids::kPattern, 2.0f);
    steps.onGestureEnd();
    EXPECT_DOUBLE_EQ(c.module().getPattern(1).clip.lengthBeats, 4.0);
    EXPECT_EQ(steps.getValue(), 16) << "the field shows the new pattern's length again";

    const int pitch = c.grid().getSelectedPitch();
    auto& density = c.view().getDrumDensityField();
    density.onGestureBegin();
    density.setValue(70);
    density.onStep(20);
    c.set(ids::kPattern, 1.0f);
    density.setValue(80);
    density.onStep(10);
    density.onGestureEnd();
    EXPECT_NEAR(c.module().getPattern(1).amountsFor(pitch).density, 0.7f, 1e-6f);
    EXPECT_NEAR(c.module().getPattern(0).amountsFor(pitch).density, 0.8f, 1e-6f);
    while (c.canvas.undo.canUndo())
        c.undo();
    EXPECT_NEAR(c.module().getPattern(0).amountsFor(pitch).density, 0.5f, 1e-6f);
    EXPECT_NEAR(c.module().getPattern(1).amountsFor(pitch).density, 0.5f, 1e-6f);
}

TEST(DrumSequencerCard, ALaneRampIsDroppedWhenAnotherPatternComesUpUnderIt) {
    DrumCard c;
    c.module().setPatternClip(0, drumseqtest::basicBeat());
    c.module().setPatternClip(1, drumseqtest::basicBeat());
    c.tick(1);
    const auto velocities = [&c](int pattern) {
        std::vector<float> all;
        for (const auto& note : c.notes(pattern))
            all.push_back(static_cast<float>(note.velocity));
        return all;
    };
    const auto before = velocities(1);
    c.grid().setSelectedPitch(kKick);
    c.grid().setLaneShown(synth::ui::DrumLaneKind::Loudness, true);
    auto& lane = c.grid().getLane(synth::ui::DrumLaneKind::Loudness);
    const auto x = [&](int step) { return lane.getLocalPoint(&c.grid(), c.cell(kKick, step)).x; };
    lane.mouseDown(mouseAt(lane, {x(0), 4.0f}, juce::ModifierKeys(kLeft)));
    ASSERT_TRUE(lane.isDragging());
    c.set(ids::kPattern, 2.0f);
    EXPECT_FALSE(lane.isDragging());
    lane.mouseDrag(mouseAt(lane, {x(8), 30.0f}, juce::ModifierKeys(kLeft)));
    lane.mouseUp(mouseAt(lane, {x(8), 30.0f}, {}));
    EXPECT_EQ(velocities(1), before);
}

TEST(DrumSequencerCard, ThePickedDrumsDensityIsOneUndoStepPerGesture) {
    DrumCard c;
    c.click(kSnare, 4);
    c.grid().setSelectedPitch(kSnare); // what a press on the row's name does
    c.tick(1);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    auto& density = c.view().getDrumDensityField();
    EXPECT_TRUE(density.getTitle().contains("density")) << density.getTitle();
    density.onGestureBegin();
    for (const int value : {60, 70, 80}) {
        density.setValue(value);
        density.onStep(10);
    }
    density.onGestureEnd();
    EXPECT_NEAR(c.module().getPattern(0).amountsFor(kSnare).density, 0.8f, 1e-6f);
    EXPECT_NEAR(c.module().getPattern(0).amountsFor(kKick).density, 0.5f, 1e-6f);
    EXPECT_EQ(c.undoSteps(), 1);
    c.undo();
    EXPECT_NEAR(c.module().getPattern(0).amountsFor(kSnare).density, 0.5f, 1e-6f);
    EXPECT_EQ(density.getValueText(), "50%");
}

TEST(DrumSequencerCard, LessDensityMarksHitsSkippedAndMoreMarksHitsAddedWithoutTouchingThePattern) {
    DrumCard c;
    c.module().setPatternClip(0, drumseqtest::basicBeat());
    c.tick(1);
    const auto drawn = c.notes().size();
    EXPECT_EQ(c.view().getPassMarks().skippedCount(), 0);
    EXPECT_EQ(c.view().getPassMarks().addedCount(), 0);
    c.set(ids::kDensity, 0.2f);
    EXPECT_GT(c.view().getPassMarks().skippedCount(), 0);
    EXPECT_EQ(c.view().getPassMarks().addedCount(), 0);
    c.set(ids::kDensity, 0.9f);
    EXPECT_EQ(c.view().getPassMarks().skippedCount(), 0);
    EXPECT_GT(c.view().getPassMarks().addedCount(), 0);
    EXPECT_EQ(c.notes().size(), drawn);
}

TEST(DrumSequencerCard, TwoCardsShareNothing) {
    DrumCard c;
    const auto other = c.addSequencer(700, 40);
    c.canvas.undo.getUndoManager().clearUndoHistory();
    c.click(kKick, 0);
    auto& otherGrid = c.view(other).getGrid();
    press(otherGrid, otherGrid.cellBounds(otherGrid.rowOfPitch(kSnare), 3).toFloat().getCentre());
    EXPECT_EQ(c.notes().size(), 1u);
    EXPECT_EQ(c.module(other).getPattern(0).clip.notes.size(), 1u);
    EXPECT_EQ(c.module(other).getPattern(0).clip.notes[0].pitch, kSnare);
    c.undo();
    EXPECT_EQ(c.notes().size(), 1u) << "the last edit was the other card's";
    EXPECT_TRUE(c.module(other).getPattern(0).clip.notes.empty());
    c.undo();
    EXPECT_TRUE(c.notes().empty());
}

TEST(DrumSequencerCard, UndoBringsBackADeletedModuleWithItsPatternThenItsHit) {
    DrumCard c;
    c.click(kKick, 0);
    c.canvas.editor.selectModule(c.id, false);
    c.canvas.editor.deleteSelection();
    ASSERT_EQ(c.canvas.processor(c.id), nullptr);
    ASSERT_TRUE(c.canvas.undo.undo());
    c.id = NodeID{};
    for (auto* node : c.canvas.engine.getGraph().getNodes())
        if (dynamic_cast<synth::DrumSequencerModule*>(node->getProcessor()) != nullptr)
            c.id = node->nodeID;
    ASSERT_NE(c.canvas.card(c.id), nullptr);
    c.tick();
    EXPECT_EQ(c.stepsOf(kKick), (Steps{0}));
    EXPECT_GT(c.grid().getCellVelocity(c.grid().rowOfPitch(kKick), 0), 0);
    ASSERT_TRUE(c.undo());
    EXPECT_TRUE(c.notes().empty());
    ASSERT_TRUE(c.redo());
    EXPECT_EQ(c.stepsOf(kKick), (Steps{0}));
}

TEST(DrumSequencerCard, TheModuleCanGoAwayInTheMiddleOfAStroke) {
    DrumCard c;
    auto& grid = c.grid();
    grid.mouseDown(mouseAt(grid, c.cell(kKick, 0), juce::ModifierKeys(kLeft)));
    c.canvas.editor.selectModule(c.id, false);
    c.canvas.editor.deleteSelection();
    EXPECT_EQ(c.canvas.card(c.id), nullptr);
}

TEST(DrumSequencerCard, ADeleteDuringAFieldsDragWritesNothingAndIsOneUndoStep) {
    for (const bool stepsField : {true, false}) {
        DrumCard c;
        auto& field = stepsField ? c.view().getStepsField() : c.view().getDrumDensityField();
        field.setWantsKeyboardFocus(true);
        // The card gives the keyboard away as it goes, which ends the drag at that moment.
        struct EndsOnHide : juce::ComponentListener {
            explicit EndsOnHide(synth::ui::CardStepper& f)
                : field(f) {}
            void componentVisibilityChanged(juce::Component&) override { field.onGestureEnd(); }
            synth::ui::CardStepper& field;
        } ends(field);
        field.onGestureBegin();
        field.setValue(30);
        field.onStep(1);
        c.card().addComponentListener(&ends);
        c.canvas.editor.selectModule(c.id, false);
        c.canvas.editor.deleteSelection();
        EXPECT_EQ(c.canvas.card(c.id), nullptr);
        EXPECT_TRUE(c.canvas.undo.canUndo());
        c.canvas.undo.undo();
        EXPECT_FALSE(c.canvas.undo.canUndo()) << "the delete is the only step";
    }
}

TEST(DrumSequencerCard, WhilePlaybackTurnsThePagesAnArrowKeyOntoAnotherPageStaysThere) {
    DrumCard c;
    c.view().getStepsField().onTypedValue("32");
    auto& follow = c.view().getPageStrip().getFollowPill();
    EXPECT_TRUE(follow.getToggleState());
    c.grid().setFocusCell({0, 15});
    EXPECT_TRUE(follow.getToggleState()) << "the same page";
    EXPECT_TRUE(c.grid().keyPressed(juce::KeyPress(juce::KeyPress::rightKey)));
    EXPECT_EQ(c.grid().getPage(), 1);
    EXPECT_FALSE(follow.getToggleState());
}

TEST(DrumSequencerCard, TheModuleCanGoAwayWithItsIdeasPanelOpen) {
    DrumCard c;
    std::unique_ptr<synth::ui::DrumIdeasPanel> panel;
    synth::ui::test_hooks::drumIdeasPanelHookForTest() = [&panel](auto p) { panel = std::move(p); };
    c.grid().getIdeasButton().onClick();
    ASSERT_NE(panel, nullptr);
    c.canvas.editor.selectModule(c.id, false);
    c.canvas.editor.deleteSelection();
    EXPECT_EQ(c.canvas.card(c.id), nullptr);
    panel->refresh();
    panel.reset();
    synth::ui::test_hooks::drumIdeasPanelHookForTest() = nullptr;
}

TEST(DrumSequencerCard, ALaneChipGrowsTheCardAndIsRememberedWithTheNode) {
    DrumCard c;
    const int before = c.card().getHeight();
    c.grid().setLaneShown(synth::ui::DrumLaneKind::Chance, true);
    EXPECT_GT(c.card().getHeight(), before);
    ASSERT_TRUE(c.module().getCardViewState().drumLanes.has_value());
    const auto saved = c.module().getCardViewState();
    EXPECT_EQ(synth::CardViewState::fromVar(saved.toVar()).drumLanes, saved.drumLanes);
    c.grid().setLaneShown(synth::ui::DrumLaneKind::Chance, false);
    EXPECT_EQ(c.card().getHeight(), before);
    EXPECT_FALSE(c.module().getCardViewState().drumLanes.has_value());
}

TEST(DrumSequencerCard, TheCardIsAsLargeAsItsEstimateAndDoubleWidth) {
    DrumCard c;
    const auto estimate = GraphEditor::estimateModuleSize("Drum Sequencer");
    EXPECT_EQ(c.card().getWidth(), 560);
    EXPECT_EQ(estimate, juce::Point<int>(c.card().getWidth(), c.card().getHeight()));
    EXPECT_EQ(c.view().getHeight(), c.view().currentLayoutHeight());
}

TEST(DrumSequencerCard, TimelineOnlyControlsAreAbsentAndNothingInTheTopRowsOverlaps) {
    DrumCard c;
    auto& grid = c.grid();
    EXPECT_FALSE(grid.getViewSwitch().isVisible());
    std::vector<juce::Component*> parts;
    for (auto* stop : c.view().keyboardStops())
        if (stop != &grid && stop->getHeight() <= 28)
            parts.push_back(stop);
    ASSERT_GE(parts.size(), 10u);
    for (size_t a = 0; a < parts.size(); ++a) {
        const auto boundsA = c.view().getLocalArea(parts[a]->getParentComponent(), parts[a]->getBounds());
        EXPECT_TRUE(c.view().getLocalBounds().contains(boundsA)) << parts[a]->getTitle();
        for (size_t b = a + 1; b < parts.size(); ++b) {
            if (parts[a]->isParentOf(parts[b]) || parts[b]->isParentOf(parts[a]))
                continue;
            const auto boundsB = c.view().getLocalArea(parts[b]->getParentComponent(), parts[b]->getBounds());
            EXPECT_FALSE(boundsA.intersects(boundsB)) << parts[a]->getTitle() << " " << boundsA.toString() << " over "
                                                      << parts[b]->getTitle() << " " << boundsB.toString();
        }
    }
}
