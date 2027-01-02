// MacroPortMotionTests.cpp
//
// Macro jacks that are no longer needed (docs/macros/menu-and-membership.md): Remove from Macro, Ungroup, dragging out
// and deleting splice port nodes out, and their jacks leave as ghosts while the graph is already final.

#include "../../Macros/MacroContainer/MacroDragTestHelpers.h"
#include "AppUndoManager.h"
#include "Modules/VCAModule.h"
#include "UI/Graph/CableRetractAnimator/CableRetractAnimator.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
#include "UI/Graph/MacroFoldAnimator/MacroFoldAnimator.h"
#include "UI/Layout/ReducedMotion.h"

#include <gtest/gtest.h>

using synth::ui::AnimationMode;

namespace {

/** Oscillator -> Filter inside an open macro, Filter -> VCA leaving it through an auto-created output jack. */
struct PortRig {
    AudioEngine engine;
    AppUndoManager undo;
    GraphEditor editor{engine, &undo};
    NodeID osc, filter, vca, port;
    juce::String macroId;

    explicit PortRig(AnimationMode mode = AnimationMode::full) {
        synth::ui::setAnimationMode(mode);
        editor.setSize(1600, 1000);
        osc = addModuleAt(editor, engine, std::make_unique<OscillatorModule>(), 100, 100);
        filter = addModuleAt(editor, engine, std::make_unique<FilterModule>(), 500, 100);
        vca = addModuleAt(editor, engine, std::make_unique<VCAModule>(), 1100, 100);
        editor.connectPorts(osc, 0, filter, 0, false, false);
        editor.connectPorts(filter, 0, vca, 0, false, false);
        editor.setSelectedNodes({osc, filter});
        macroId = editor.getMacroController().groupSelectionIntoMacro(/*autoCreatePorts=*/true);
        editor.getMacroController().setMacroCollapsed(macroId, false);
        if (const auto* macro = editor.getMacros().find(macroId); macro != nullptr && !macro->ports.empty())
            port = nodeIdForUuid(engine, macro->ports.front().nodeUuid);
        land();
        editor.getCardGlideForTest().setForceAnimateForTest(true); // not on screen: the motion is what is under test
        editor.getCableRetractForTest().setForceMotionForTest(true);
    }
    ~PortRig() {
        land();
        synth::ui::setAnimationMode(AnimationMode::followSystem);
    }
    void land() {
        editor.finishCardGlideForTest();
        editor.finishHullGlideForTest();
        editor.finishCableRetractForTest();
    }
    /** Drops every cable on `side` of the jack, leaving it wired on the other side only. */
    void unpatch(bool outerSide) {
        for (const auto& c : engine.getGraph().getConnections())
            if (outerSide ? c.source.nodeID == port : c.destination.nodeID == port)
                engine.getGraph().removeConnection(c);
    }
    bool alive(NodeID id) { return engine.getGraph().getNodeForId(id) != nullptr; }
    void expectGhostsOf(NodeID gone) {
        EXPECT_FALSE(alive(gone)) << "the graph change is immediate";
        EXPECT_EQ(findComponent(editor, gone), nullptr) << "nothing left to click";
        EXPECT_GT(editor.getCardGlideForTest().exitGhostCount(), 0) << "the jack leaves as a ghost";
        EXPECT_TRUE(editor.getCableRetractForTest().isLive()) << "and its cables with it";
        EXPECT_GT(editor.getCardGlideForTest().timeline().totalMs(), 0.0);
    }
};

} // namespace

TEST(MacroPortMotion, RemoveFromMacroFadesTheUnusedJackAndItsCables) {
    PortRig rig;
    ASSERT_NE(rig.port.uid, 0u);
    rig.editor.getMacroController().removeNodeFromMacro(rig.filter);
    rig.expectGhostsOf(rig.port);
    rig.land();

    // Undo puts the jack back (growing in), redo takes it away again with the same motion.
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.alive(rig.port));
    EXPECT_TRUE(rig.editor.getCardGlideForTest().isLive());
    rig.land();
    ASSERT_TRUE(rig.undo.redo());
    rig.expectGhostsOf(rig.port);
}

TEST(MacroPortMotion, UngroupFadesTheJacksOfAnOpenMacro) {
    PortRig rig;
    ASSERT_NE(rig.port.uid, 0u);
    rig.editor.setSelectedNodes({rig.osc, rig.filter});
    rig.editor.getMacroController().ungroupSelection();
    rig.expectGhostsOf(rig.port);
}

TEST(MacroPortMotion, ASecondUndoInTheMiddleOfTheFadeLandsOnTheRightGraph) {
    PortRig rig;
    rig.editor.getMacroController().removeNodeFromMacro(rig.filter);
    ASSERT_TRUE(rig.undo.undo());
    ASSERT_TRUE(rig.undo.redo());
    EXPECT_FALSE(rig.alive(rig.port));
    rig.land();
    EXPECT_FALSE(rig.editor.getCardGlideForTest().isLive());
    EXPECT_FALSE(rig.editor.getCableRetractForTest().isLive());
}

TEST(MacroPortMotion, AnimationsOffLandsAtOnce) {
    PortRig rig(AnimationMode::off);
    rig.editor.getMacroController().removeNodeFromMacro(rig.filter);
    EXPECT_FALSE(rig.alive(rig.port));
    EXPECT_EQ(rig.editor.getCardGlideForTest().exitGhostCount(), 0);
    EXPECT_FALSE(rig.editor.getCableRetractForTest().isLive());
}

TEST(MacroPortMotion, DraggingAModuleOutFadesTheUnusedJack) {
    PortRig rig;
    ASSERT_NE(rig.port.uid, 0u);
    auto* filter = findComponent(rig.editor, rig.filter);
    ASSERT_NE(filter, nullptr);
    dragBodyBy(*filter, {0, 700}, kCmdClick);
    ASSERT_FALSE(rig.alive(rig.port));
    EXPECT_GT(rig.editor.getCardGlideForTest().exitGhostCount(), 0) << "the jack leaves as a ghost";
    rig.land();
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.alive(rig.port));
    rig.land();
    ASSERT_TRUE(rig.undo.redo());
    EXPECT_FALSE(rig.alive(rig.port));
    EXPECT_GT(rig.editor.getCardGlideForTest().exitGhostCount(), 0);
}

// A jack patched on one side only is left with no cable at all when the module on that side is deleted.
TEST(MacroPortMotion, DeletingAModuleInTheMacroFadesTheJackItLeavesUnused) {
    PortRig rig;
    ASSERT_NE(rig.port.uid, 0u);
    rig.unpatch(/*outerSide=*/true);
    for (const auto& c : rig.engine.getGraph().getConnections())
        if (c.destination.nodeID == rig.filter)
            rig.engine.getGraph().removeConnection(c); // nothing to heal into the jack
    rig.editor.updateComponents();
    rig.land();
    rig.editor.requestDeleteModule(rig.filter);
    ASSERT_FALSE(rig.alive(rig.port));
    EXPECT_EQ(rig.editor.getCardGlideForTest().exitGhostCount(), 2) << "the module and its jack";
    EXPECT_TRUE(rig.editor.getCableRetractForTest().isLive()) << "and the cables with them";
    rig.land();
    ASSERT_TRUE(rig.undo.undo());
    EXPECT_TRUE(rig.alive(rig.port));
    rig.land();
    ASSERT_TRUE(rig.undo.redo());
    EXPECT_FALSE(rig.alive(rig.port));
    EXPECT_EQ(rig.editor.getCardGlideForTest().exitGhostCount(), 2);
}

TEST(MacroPortMotion, DeletingASelectionFadesTheJackItLeavesUnused) {
    PortRig rig;
    ASSERT_NE(rig.port.uid, 0u);
    rig.unpatch(/*outerSide=*/false);
    rig.editor.updateComponents();
    rig.land();
    rig.editor.setSelectedNodes({rig.vca});
    rig.editor.deleteSelection();
    ASSERT_FALSE(rig.alive(rig.port));
    EXPECT_EQ(rig.editor.getCardGlideForTest().exitGhostCount(), 2) << "the module and the jack";
    EXPECT_TRUE(rig.editor.getCableRetractForTest().isLive()) << "and the cables with them";
}

// A closed macro unfolds out of its card instead: the cables of its modules draw out as they land.
TEST(MacroPortMotion, UngroupingAClosedMacroDrawsTheCablesOutAsItUnfolds) {
    PortRig rig;
    rig.editor.getMacroController().setMacroCollapsed(rig.macroId, true);
    rig.land();
    rig.editor.getCardGlideForTest().fold().land();
    rig.editor.setSelectedNodes({rig.osc, rig.filter});
    rig.editor.getMacroController().ungroupSelection();
    ASSERT_FALSE(rig.alive(rig.port));
    auto& fold = rig.editor.getCardGlideForTest().fold();
    ASSERT_TRUE(fold.isLive());
    fold.applyAtMs(fold.totalMs() - 1.0);
    EXPECT_EQ(fold.drawnCables().size(), 2u) << "osc to filter and filter to VCA, each once";
}
