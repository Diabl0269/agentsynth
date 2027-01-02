// Cables on a macro's Snap X, Y and Z: where they end on a folded, an open and a nested macro, and a drop on a
// knob of the panel. A drop on the button is in SnapshotsCableTests.cpp, with the module cards'.
#include "MacroSnapshotsCardRig.h"
#include "UI/Graph/ModDot/ModDotButton.h"
#include "UI/Graph/ModDot/ModSourceCatalog.h"

using macro_snapshot_test::FoldedMacro;

namespace {
/** Two snapshots, the LFO on the panel's Snap X, and the panel shut. */
void wireLfo(FoldedMacro& rig) {
    rig.addTwo();
    auto& knob = rig.panel().knob(0);
    rig.dropCable(rig.lfo(), knob, knob.getLocalBounds().toFloat().getCentre());
    rig.click(rig.feature().button());
    ASSERT_EQ(rig.feature().sourcesOn(0), 1);
}
} // namespace

TEST(MacroSnapshotsCables, ACableEndsOnTheCornerWhileClosedAndOnTheKnobWhileOpen) {
    FoldedMacro rig;
    wireLfo(rig);
    auto cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    EXPECT_TRUE(cable->endsOnSnapshotsButton);
    auto& button = rig.feature().button();
    EXPECT_LT(cable->p2.getDistanceFrom(rig.canvas().getLocalPoint(&button, button.dotCentre())), 1.0f);

    rig.openPanel();
    cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    EXPECT_TRUE(cable->landsOnKnob);
    EXPECT_FALSE(cable->endsOnSnapshotsButton);
    const auto knob = rig.canvas().getLocalArea(&rig.panel(), rig.panel().knob(0).getBounds()).toFloat();
    EXPECT_TRUE(knob.expanded(4.0f).contains(cable->p2)) << cable->p2.toString() << " not on " << knob.toString();
    EXPECT_NE(rig.panel().modDotButton(0), nullptr) << "the knob's own list of sources";
}

TEST(MacroSnapshotsCables, ADropOnAPanelKnobIsOneUndoStepAndMovesBothModules) {
    FoldedMacro rig;
    rig.addTwo();
    rig.lfo();
    const auto before = rig.json();
    auto& knob = rig.panel().knob(1);
    rig.dropCable(rig.lfo(), knob, knob.getLocalBounds().toFloat().getCentre());
    EXPECT_EQ(rig.feature().sourcesOn(1), 1);
    EXPECT_EQ(rig.feature().sourcesOn(0), 0);
    ASSERT_TRUE(rig.undo().undo());
    rig.tick();
    EXPECT_EQ(rig.json(), before);
    ASSERT_TRUE(rig.undo().redo());
    rig.tick();
    EXPECT_EQ(rig.feature().sourcesOn(1), 1);
}

TEST(MacroSnapshotsCables, AnOpenMacrosCableEndsOnItsBorder) {
    FoldedMacro rig;
    wireLfo(rig);
    rig.fold(false);
    const auto cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value()) << "the ring is still moved, and nothing would show by what";
    const auto hull = rig.editor().getMacroController().macroHullBounds(rig.macro);
    EXPECT_FLOAT_EQ(cable->p2.x, (float)hull.getX());
    EXPECT_TRUE(cable->p2.y > (float)hull.getY() && cable->p2.y < (float)hull.getBottom());
    EXPECT_FALSE(cable->endsOnSnapshotsButton);
}

TEST(MacroSnapshotsCables, ANestedMacrosCableEndsOnTheFoldedMacroAroundIt) {
    FoldedMacro rig;
    wireLfo(rig);
    rig.editor().setSelectedNodes(
        {rig.member(rig.macro, "Filter")->nodeID, rig.member(rig.macro, "Distortion")->nodeID, rig.add("Delay")});
    const auto outer = rig.editor().getMacroController().groupSelectionIntoMacro();
    rig.editor().getMacroController().setMacroCollapsed(outer, true);
    rig.tick();
    const auto cable = rig.snapCable();
    ASSERT_TRUE(cable.has_value());
    EXPECT_FALSE(cable->endsOnSnapshotsButton) << "that button is the outer macro's own map";
    EXPECT_TRUE(rig.card(outer).getBounds().toFloat().expanded(2.0f).contains(cable->p2)) << cable->p2.toString();
}

TEST(MacroSnapshotsCables, ASourceInsideTheMacroShowsADotAndNoWire) {
    FoldedMacro rig;
    rig.editor().getMacroController().setMacroCollapsed(rig.macro, false);
    const auto lfo = rig.lfo();
    const std::vector<juce::AudioProcessorGraph::NodeID> all{rig.member(rig.macro, "Filter")->nodeID,
                                                             rig.member(rig.macro, "Distortion")->nodeID, lfo};
    rig.selectMacro(rig.macro);
    rig.editor().getMacroController().ungroupSelection();
    rig.editor().setSelectedNodes(all);
    rig.macro = rig.editor().getMacroController().groupSelectionIntoMacro();
    rig.fold(true);
    rig.addTwo();
    rig.click(rig.feature().button());
    const auto wired =
        rig.mc.getAudioEngine().addModRouting(lfo, 0, rig.node()->nodeID, rig.feature().snapshots().channelFor(0));
    ASSERT_NE(wired, juce::AudioProcessorGraph::NodeID());
    rig.editor().updateComponents();
    rig.tick();
    EXPECT_FALSE(rig.snapCable().has_value());
    ASSERT_EQ(rig.feature().undrawnCables().size(), 1u);
    EXPECT_TRUE(rig.feature().undrawnCables()[0].endsOnSnapshotsButton);
    rig.openPanel();
    ASSERT_EQ(rig.feature().undrawnCables().size(), 1u);
    EXPECT_TRUE(rig.feature().undrawnCables()[0].landsOnKnob);
}

TEST(MacroSnapshotsCables, ALfoOnTheRingMovesBothModules) {
    FoldedMacro rig;
    wireLfo(rig);
    float low = 1.0f, high = 0.0f, mixLow = 1.0f, mixHigh = 0.0f;
    for (int i = 0; i < 400; ++i) {
        rig.driver->renderBlocks(1);
        const float c = rig.knob(rig.macro, "Filter", "cutoff").getValue();
        const float m = rig.knob(rig.macro, "Distortion", "mix").getValue();
        low = std::min(low, c), high = std::max(high, c), mixLow = std::min(mixLow, m), mixHigh = std::max(mixHigh, m);
    }
    EXPECT_GT(high - low, 0.1f);
    EXPECT_GT(mixHigh - mixLow, 0.1f);
}
