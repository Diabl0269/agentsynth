// A macro's snapshots in the whole app: a copy, an undo and a macro around the macro each move the right modules.
#include "MacroSnapshotAppRig.h"

using macro_snapshot_test::MacroApp;

TEST(MacroSnapshotAppTest, ACopiedMacroMovesItsOwnModulesAndSoAfterUndoAndRedo) {
    MacroApp app;
    app.saveTwo();
    app.expectRingMoves(app.macro, 0.0f);
    app.expectRingMoves(app.macro, 1.0f);

    const auto copy = app.paste();
    ASSERT_TRUE(copy.isNotEmpty());
    app.expectRingMoves(copy, 0.0f);
    app.expectAt(app.macro, 1.0f);
    app.expectRingMoves(app.macro, 0.0f);
    app.expectRingMoves(copy, 1.0f);
    app.expectAt(app.macro, 0.0f);

    ASSERT_TRUE(app.mc.getUndoManager().undo());
    app.hearTheGraph();
    ASSERT_EQ(app.macros().find(copy), nullptr);
    app.expectRingMoves(app.macro, 1.0f);
    ASSERT_TRUE(app.mc.getUndoManager().redo());
    app.hearTheGraph();
    app.expectRingMoves(copy, 0.0f);
    app.expectAt(app.macro, 1.0f);
}

TEST(MacroSnapshotAppTest, AMacroAroundAMacroIsPlayedFromTheOutside) {
    MacroApp app;
    app.saveTwo();
    const auto inner = app.macro;
    const auto delay = app.add("Delay"); // the app groups two things or more
    app.editor().setSelectedNodes(
        {app.member(inner, "Filter")->nodeID, app.member(inner, "Distortion")->nodeID, delay});
    app.macro = app.editor().getMacroController().groupSelectionIntoMacro();
    app.hearTheGraph();
    ASSERT_TRUE(app.macro.isNotEmpty());
    ASSERT_NE(app.macro, inner);
    auto* ring =
        findParameterByID(synth::macroSnapshotsNode(app.graph(), app.macros(), inner)->getProcessor(), "snapX");
    ring->setValueNotifyingHost(0.0f);
    app.save("Left", 0.0f);
    ring->setValueNotifyingHost(1.0f);
    app.save("Right", 1.0f);
    for (const float x : {0.0f, 1.0f}) {
        auto* outer = synth::macroSnapshotsNode(app.graph(), app.macros(), app.macro);
        findParameterByID(outer->getProcessor(), "snapX")->setValueNotifyingHost(x);
        app.driver->renderBlocks(200);
        app.expectAt(inner, x);
    }
}
