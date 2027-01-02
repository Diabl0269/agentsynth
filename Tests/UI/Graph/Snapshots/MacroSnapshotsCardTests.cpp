// A folded macro's Snapshots button and panel: what the first save makes, where a knob edit goes, and that an undo, an
// ungroup, a delete, an unfold and a project load each leave the panel on a live map or take it away.
#include "MacroFace.h"
#include "MacroSnapshotsCardRig.h"
#include "UI/Graph/CardWidgets/CardChipPaint.h"
#include "UI/Layout/ActionTexts.h"
#include "UI/Macros/MacroCardComponent/MacroCardComponent.h"
#include "UI/ModuleViews/ShapeEditor/PerNoteBar.h"

using macro_snapshot_test::FoldedMacro;

namespace {
/** Filter cutoff and Distortion mix on the macro's own face. */
void giveFace(FoldedMacro& rig) {
    synth::MacroFace face;
    face.widthStep = 1.5;
    synth::CardSection section;
    section.id = "tone";
    section.title = "Tone";
    section.columns = 2;
    for (const auto& [type, param] : {std::pair{"Filter", "cutoff"}, std::pair{"Distortion", "mix"}}) {
        synth::CardParamItem item;
        item.paramId = param;
        item.node = rig.member(rig.macro, type)->properties["uuid"].toString();
        section.items.push_back(item);
    }
    face.layout.sections.push_back(section);
    rig.editor().getMacroController().setMacroFace(rig.macro, face);
    rig.tick();
}
} // namespace

TEST(MacroSnapshotsCard, TheButtonOpensAnEmptyPanelAndMakesNothingUntilTheFirstSave) {
    FoldedMacro rig;
    const auto before = rig.json();
    EXPECT_FALSE(rig.feature().button().isGlyphFilled()) << "nothing is saved";
    EXPECT_TRUE(rig.feature().button().getTooltip().contains(synth::ui::actiontext::kMacroSnapshotsTip))
        << rig.feature().button().getTooltip();
    rig.openPanel();
    EXPECT_EQ(rig.node(), nullptr);
    EXPECT_EQ(rig.json(), before);
    EXPECT_TRUE(rig.panel().addButton().isEnabled());
    EXPECT_TRUE(rig.panel().isHintShown());
    EXPECT_FALSE(rig.panel().isKnobShown(0));
    rig.click(rig.feature().button());
    EXPECT_FALSE(rig.feature().isOpen());
    EXPECT_EQ(rig.json(), before);
}

TEST(MacroSnapshotsCard, TheFirstAddMakesTheMapInOneUndoStepAndThePanelStaysThroughUndoAndRedo) {
    FoldedMacro rig;
    rig.openPanel();
    const auto before = rig.json();
    rig.click(rig.panel().addButton());
    ASSERT_NE(rig.node(), nullptr);
    EXPECT_EQ(rig.saved(), 1);
    EXPECT_EQ(&rig.feature().snapshots(), rig.map()) << "the panel still shows the empty map";
    const auto after = rig.json();
    for (int round = 0; round < 2; ++round) {
        ASSERT_TRUE(rig.undo().undo());
        rig.tick();
        EXPECT_EQ(rig.node(), nullptr);
        EXPECT_EQ(rig.json(), before);
        ASSERT_TRUE(rig.feature().isOpen());
        EXPECT_TRUE(rig.panel().isHintShown());
        ASSERT_TRUE(rig.undo().redo());
        rig.tick();
        EXPECT_EQ(rig.json(), after);
        ASSERT_TRUE(rig.feature().isOpen());
        EXPECT_EQ(&rig.feature().snapshots(), rig.map());
    }
    rig.click(rig.panel().addButton()); // on the map that came back
    EXPECT_EQ(rig.saved(), 2);
}

TEST(MacroSnapshotsCard, TwoSnapshotsAddedInThePanelMoveBothModulesWithTheRing) {
    FoldedMacro rig;
    rig.addTwo();
    EXPECT_EQ(rig.saved(), 2);
    EXPECT_TRUE(rig.panel().isKnobShown(0));
    rig.expectRingMoves(rig.macro, 0.0f);
    rig.expectRingMoves(rig.macro, 1.0f);
    ASSERT_TRUE(rig.undo().undo());
    rig.tick();
    EXPECT_EQ(rig.saved(), 1);
    ASSERT_TRUE(rig.undo().redo());
    rig.tick();
    EXPECT_EQ(rig.saved(), 2);
    rig.expectRingMoves(rig.macro, 0.0f);
}

TEST(MacroSnapshotsCard, TheTitleIsTheMacrosNameAndThereIsNoNotesSection) {
    FoldedMacro rig;
    rig.editor().getMacroController().renameMacro(rig.macro, "Growl");
    rig.addTwo();
    EXPECT_EQ(rig.feature().title(), "Growl");
    EXPECT_TRUE(rig.feature().button().getTitle().startsWith("Growl"));
    EXPECT_FALSE(rig.panel().notes().isVisible());
    EXPECT_EQ(rig.editor().getModuleTitle(rig.node()->nodeID, rig.node()->getProcessor()), "Growl")
        << "what a lane and the modulation list call it";
}

TEST(MacroSnapshotsCard, AModulesKnobEditGoesToTheNearestSnapshotAndToTheSelectedOne) {
    FoldedMacro rig;
    rig.addTwo();
    rig.map()->setSelected(-1);
    rig.expectRingMoves(rig.macro, 0.0f);
    rig.fold(false); // the modules' own cards show; the map plays on
    auto& cutoff = rig.knob(rig.macro, "Filter", "cutoff");
    const auto turn = [&](float to) {
        cutoff.beginChangeGesture();
        cutoff.setValueNotifyingHost(to);
        cutoff.endChangeGesture();
        rig.play(10);
    };
    turn(0.35f);
    EXPECT_NEAR(rig.savedCutoff(0), 0.35f, 1e-3f);
    EXPECT_NEAR(rig.savedCutoff(1), 0.9f, 1e-3f);
    rig.fold(true);
    rig.openPanel();
    rig.map()->setSelected(1);
    rig.tick();
    EXPECT_EQ(rig.panel().statusText(), "Knobs edit " + rig.map()->list()[1].name);
    turn(0.6f);
    EXPECT_NEAR(rig.savedCutoff(0), 0.35f, 1e-3f);
    EXPECT_NEAR(rig.savedCutoff(1), 0.6f, 1e-3f);
}

TEST(MacroSnapshotsCard, TheMapPlaysOnWhileTheMacroIsOpenAndThePanelGoesWithTheFold) {
    FoldedMacro rig;
    rig.addTwo();
    ASSERT_TRUE(rig.feature().isOpen());
    rig.fold(false);
    EXPECT_FALSE(rig.feature().isOpen());
    rig.expectRingMoves(rig.macro, 0.0f);
    rig.expectRingMoves(rig.macro, 1.0f);
    rig.fold(true);
    rig.openPanel();
    EXPECT_EQ(rig.feature().snapshots().list().size(), 2u);
}

TEST(MacroSnapshotsCard, DeletingTheLastSnapshotTakesTheMapAwayInOneStepAndUndoBringsItBack) {
    FoldedMacro rig;
    rig.addTwo();
    rig.panel().map().onDeleteDot(0);
    rig.tick();
    ASSERT_EQ(rig.saved(), 1);
    const auto one = rig.json();
    rig.panel().map().onDeleteDot(0);
    rig.tick();
    EXPECT_EQ(rig.node(), nullptr);
    EXPECT_FALSE(rig.feature().button().isGlyphFilled());
    ASSERT_TRUE(rig.feature().isOpen());
    EXPECT_TRUE(rig.panel().isHintShown());
    ASSERT_TRUE(rig.undo().undo());
    rig.tick();
    EXPECT_EQ(rig.json(), one);
    ASSERT_TRUE(rig.feature().isOpen());
    EXPECT_EQ(&rig.feature().snapshots(), rig.map());
    ASSERT_TRUE(rig.undo().redo());
    rig.tick();
    EXPECT_EQ(rig.node(), nullptr);
}

TEST(MacroSnapshotsCard, AnUngroupWithThePanelOpenTakesItAwayAndUndoBringsTheMapBack) {
    FoldedMacro rig;
    rig.addTwo();
    const auto before = rig.json();
    rig.selectMacro(rig.macro);
    rig.editor().getMacroController().ungroupSelection();
    rig.tick();
    EXPECT_TRUE(rig.macros().getAll().empty());
    EXPECT_EQ(rig.panels().openCard(), nullptr);
    ASSERT_TRUE(rig.undo().undo());
    rig.tick();
    EXPECT_EQ(rig.json(), before);
    rig.openPanel();
    EXPECT_EQ(&rig.feature().snapshots(), rig.map());
    rig.expectRingMoves(rig.macro, 0.0f);
}

TEST(MacroSnapshotsCard, ADeletedMacroTakesItsPanelAndUndoBringsTheMapBack) {
    FoldedMacro rig;
    rig.addTwo();
    const auto before = rig.json();
    rig.editor().getMacroController().deleteMacroAndMembers(rig.macro);
    rig.tick();
    EXPECT_TRUE(rig.macros().getAll().empty());
    EXPECT_EQ(rig.panels().openCard(), nullptr);
    ASSERT_TRUE(rig.undo().undo());
    rig.tick();
    EXPECT_EQ(rig.json(), before);
    rig.openPanel();
    rig.expectRingMoves(rig.macro, 1.0f);
}

TEST(MacroSnapshotsCard, AProjectOpenedWithThePanelOpenLeavesNothingOfTheOldMap) {
    FoldedMacro rig;
    const auto file = juce::File::createTempFile(".agsproj");
    rig.addTwo();
    ASSERT_TRUE(rig.mc.saveProjectForTest(file));
    ASSERT_TRUE(rig.mc.openProjectForTest(file));
    rig.tick();
    ASSERT_NE(rig.map(), nullptr);
    EXPECT_EQ(rig.saved(), 2);
    if (rig.feature().isOpen()) // the same macro came back, and its panel with it
        EXPECT_EQ(&rig.feature().snapshots(), rig.map());
    rig.expectRingMoves(rig.macro, 0.0f);
    rig.openPanel();
    rig.mc.newPatchForTest();
    rig.hearTheGraph();
    EXPECT_EQ(rig.panels().openCard(), nullptr);
    file.deleteRecursively();
}

TEST(MacroSnapshotsCard, ACopysRingMovesTheCopysModulesOnly) {
    FoldedMacro rig;
    rig.addTwo();
    rig.expectRingMoves(rig.macro, 0.0f);
    const auto copy = rig.paste();
    ASSERT_TRUE(copy.isNotEmpty());
    rig.tick();
    auto& theirs = rig.feature(copy);
    rig.click(theirs.button());
    ASSERT_TRUE(theirs.isOpen());
    EXPECT_FALSE(rig.feature().isOpen()) << "one panel at a time";
    theirs.panel()->knob(0).setValue(1.0, juce::sendNotificationSync);
    rig.play(200);
    rig.expectAt(copy, 1.0f);
    rig.expectAt(rig.macro, 0.0f);
}

TEST(MacroSnapshotsCard, AnInnerMacrosPanelGoesWhenTheOuterOneFoldsOverIt) {
    FoldedMacro rig;
    rig.addTwo();
    const auto extra = rig.add("Delay");
    rig.editor().setSelectedNodes(
        {rig.member(rig.macro, "Filter")->nodeID, rig.member(rig.macro, "Distortion")->nodeID, extra});
    const auto outer = rig.editor().getMacroController().groupSelectionIntoMacro();
    rig.tick();
    ASSERT_NE(outer, rig.macro);
    ASSERT_TRUE(rig.macros().find(rig.macro)->collapsed);
    rig.editor().getMacroController().setMacroCollapsed(outer, false);
    rig.tick();
    ASSERT_TRUE(rig.card().isVisible());
    rig.openPanel();
    ASSERT_EQ(rig.panels().openCard(), &rig.feature());
    rig.editor().getMacroController().setMacroCollapsed(outer, true);
    rig.tick();
    EXPECT_EQ(rig.panels().openCard(), nullptr);
    rig.expectRingMoves(rig.macro, 0.0f);
    auto& around = rig.feature(outer);
    rig.click(around.button());
    rig.click(around.panel()->addButton());
    auto* node = synth::macroSnapshotsNode(rig.graph(), rig.macros(), outer);
    ASSERT_NE(node, nullptr);
    EXPECT_EQ(rig.saved(), 2) << "the inner map is untouched";
}

TEST(MacroSnapshotsCard, OneLineNamesTheModulesTheRingLeavesAlone) {
    FoldedMacro rig;
    rig.addTwo();
    EXPECT_TRUE(rig.panel().leftOutText().isEmpty());
    std::vector<juce::AudioProcessorGraph::NodeID> all{rig.member(rig.macro, "Filter")->nodeID,
                                                       rig.member(rig.macro, "Distortion")->nodeID};
    for (const auto& [type, line] : {std::pair{"Voice Mixer", "1 module does not move with the ring"},
                                     std::pair{"Sequencer", "2 modules do not move with the ring"}}) {
        rig.selectMacro(rig.macro);
        rig.editor().getMacroController().ungroupSelection();
        all.push_back(rig.add(type));
        rig.editor().setSelectedNodes(all);
        rig.macro = rig.editor().getMacroController().groupSelectionIntoMacro();
        rig.fold(true);
        rig.addTwo();
        EXPECT_EQ(rig.panel().leftOutText(), line);
        EXPECT_TRUE(rig.panel().leftOutLabel().getTooltip().contains(type)) << rig.panel().leftOutLabel().getTooltip();
    }
}

TEST(MacroSnapshotsCard, TheFacesKnobsShowTheRingAndTheirEditGoesToTheSnapshot) {
    FoldedMacro rig;
    giveFace(rig);
    rig.addTwo();
    auto& cutoff = rig.knob(rig.macro, "Filter", "cutoff");
    auto& mix = rig.knob(rig.macro, "Distortion", "mix");
    const auto shown = [&](juce::RangedAudioParameter& p) {
        return p.convertTo0to1((float)rig.faceKnob(p).getValue());
    };
    rig.map()->setSelected(-1);
    for (const float x : {0.0f, 1.0f}) {
        rig.expectRingMoves(rig.macro, x);
        synth::test::waitUntil([&] {
            rig.tick();
            return std::abs(shown(mix) - x) < 0.01f;
        });
        EXPECT_NEAR(shown(cutoff), x > 0.5f ? 0.9f : 0.2f, 0.01f);
        EXPECT_NEAR(shown(mix), x, 0.01f);
    }
    auto& knob = rig.faceKnob(cutoff);
    snapshot_test::pressAndDrag(knob, knob.getLocalBounds().toFloat().getCentre().translated(0.0f, -8.0f),
                                {0.0f, 40.0f});
    rig.play(10);
    EXPECT_LT(rig.savedCutoff(1), 0.88f) << "the ring rests on the second";
    EXPECT_NEAR(rig.savedCutoff(0), 0.2f, 1e-3f);
}

TEST(MacroSnapshotsCard, TheButtonStandsLeftOfTheHeadersChipsAndCoversNothing) {
    FoldedMacro rig;
    for (const bool faced : {false, true}) {
        SCOPED_TRACE(faced);
        if (faced)
            giveFace(rig);
        auto& card = dynamic_cast<MacroCardComponent&>(rig.card());
        const auto button = card.getSnapshotsCard().button().getBounds();
        const auto fold = card.getFoldButton()->getBounds();
        EXPECT_TRUE(card.getLocalBounds().contains(button));
        EXPECT_EQ(button.getCentreY(), fold.getCentreY());
        EXPECT_EQ(button.getWidth(), fold.getWidth());
        EXPECT_EQ(button.getHeight(), fold.getHeight());
        EXPECT_LT(button.getRight(), fold.getRight());
        if (auto* edit = card.getEditButton())
            EXPECT_EQ(edit->getX() - button.getX(), fold.getX() - edit->getX()) << "one step apart";
        const auto chip = synth::ui::cardChipIn(button);
        EXPECT_LE(card.getToggleBadgeBoundsForTest(true).getRight(), chip.getX());
        EXPECT_LE((float)card.getTitleRowBoundsForTest().getRight(), card.getToggleBadgeBoundsForTest(false).getX());
    }
}
