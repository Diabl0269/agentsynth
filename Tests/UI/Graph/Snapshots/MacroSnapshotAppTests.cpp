// A macro's snapshots in the whole app: a copy, an undo and a macro around the macro each move the right modules.
#include "KeepOutMenuRig.h"
#include "MacroSnapshotAppRig.h"

using namespace keep_out_test;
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

// ---- "Keep out of snapshots" in the knobs' menus ----

namespace {

juce::PopupMenu memberMenu(MacroApp& app, const char* type, const char* paramId) {
    return sharedItems(app.editor(), app.member(app.macro, type)->nodeID, paramId);
}

} // namespace

TEST(KeepOutMenu, InAMacroItKeepsTheKnobOutOfTheMacrosMap) {
    macro_snapshot_test::MacroApp app;
    EXPECT_FALSE(keepOutItem(memberMenu(app, "Distortion", "mix")));
    app.saveTwo();
    app.expectRingMoves(app.macro, 0.0f);
    EXPECT_FALSE(pick(memberMenu(app, "Distortion", "mix")));
    auto& map = *synth::snapshotsOf(synth::macroSnapshotsNode(app.graph(), app.macros(), app.macro)->getProcessor());
    const auto uuid = app.member(app.macro, "Distortion")->properties["uuid"].toString();
    EXPECT_EQ(map.keptOut(), juce::StringArray{synth::MacroSnapshots::keptOutId(uuid, "mix")});
    findParameterByID(synth::macroSnapshotsNode(app.graph(), app.macros(), app.macro)->getProcessor(), "snapX")
        ->setValueNotifyingHost(1.0f);
    app.driver->renderBlocks(200);
    EXPECT_NEAR(app.knob(app.macro, "Distortion", "mix").getValue(), 0.0f, 1e-3f);
    EXPECT_NEAR(app.knob(app.macro, "Filter", "cutoff").getValue(), 0.9f, 1e-3f);
    EXPECT_TRUE(keepOutItem(memberMenu(app, "Distortion", "mix"))->isTicked);

    // Setting the ring above made no undo step, so the last one is the pick.
    EXPECT_TRUE(app.mc.getUndoManager().undo());
    app.hearTheGraph();
    EXPECT_FALSE(keepOutItem(memberMenu(app, "Distortion", "mix"))->isTicked);
    app.expectRingMoves(app.macro, 1.0f);
}

TEST(KeepOutMenu, NamesTheMapThatMovesTheKnob) {
    macro_snapshot_test::MacroApp app;
    app.saveTwo();
    auto& own = *synth::snapshotsOf(app.member(app.macro, "Distortion")->getProcessor());
    auto& map = *synth::snapshotsOf(synth::macroSnapshotsNode(app.graph(), app.macros(), app.macro)->getProcessor());
    EXPECT_FALSE(keepOutItem(memberMenu(app, "Distortion", "snapX")));
    own.setList({own.capture("A")});
    EXPECT_EQ(own.keepOutFor("mix")->map, &map) << "a single one of its own moves nothing";
    own.setList({own.capture("A"), own.capture("B")});
    EXPECT_EQ(own.keepOutFor("mix")->map, &own);
    EXPECT_EQ(own.keepOutFor("snapX")->map, &map);
}
