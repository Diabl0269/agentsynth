// MacroPortMotionTests.cpp
//
// Macro jacks that are no longer needed (docs/macros/menu-and-membership.md): Remove from Macro and Ungroup splice port
// nodes out, and their jacks and cables leave as ghosts while the graph is already final.

#include "../../Macros/MacroContainer/MacroDragTestHelpers.h"
#include "AppUndoManager.h"
#include "Modules/VCAModule.h"
#include "UI/Graph/CableRetractAnimator/CableRetractAnimator.h"
#include "UI/Graph/CardGlideAnimator/CardGlideAnimator.h"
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
