// A module's snapshots as the list a morph map edits: every edit is one undo step, the last dot may go, and an edit
// finds its snapshot by identity rather than by place or name.

#include "AppUndoManager.h"
#include "Modules/Snapshots/RestingValue.h"
#include "SnapshotTestRig.h"
#include "UI/Graph/Snapshots/SnapshotListAdapter.h"
#include "UI/ModuleViews/MorphMap/MorphMap.h"
#include "UI/ModuleViews/ShapeEditor/ShapeMapController.h"

using namespace snapshot_test;
using synth::ui::MorphMap;

namespace {

struct ListRig : Rig {
    AppUndoManager undo;
    std::unique_ptr<synth::ui::SnapshotListAdapter> adapter;
    MorphMap map;
    std::unique_ptr<synth::ui::ShapeMapController> controller;

    ListRig()
        : Rig(false) {
        adapter = std::make_unique<synth::ui::SnapshotListAdapter>(delay(), snapshots(), &undo, engine.getGraph());
        controller = std::make_unique<synth::ui::ShapeMapController>(map, *adapter);
        map.setSize(258, 170);
        controller->refresh();
    }
    juce::StringArray names() {
        juce::StringArray out;
        for (const auto& s : snapshots().list())
            out.add(s.name);
        return out;
    }
    bool undoStep() { return undo.undo(); }
    bool redoStep() { return undo.redo(); }
};

} // namespace

TEST(SnapshotListAdapter, EachEditOfTheListIsOneUndoStepAndRedoesExactly) {
    const std::vector<std::pair<const char*, std::function<void(ListRig&)>>> edits = {
        {"add", [](ListRig& r) { r.controller->addShapeAt(0.4f, 0.4f); }},
        {"rename", [](ListRig& r) { r.controller->renameShape(0, "Quiet"); }},
        {"delete", [](ListRig& r) { r.controller->deleteShape(0); }},
        {"duplicate", [](ListRig& r) { r.controller->duplicateShape(1); }},
        {"recolour",
         [](ListRig& r) {
             r.map.onPreviewDotColour(0, juce::Colours::red);
             r.map.onCommitDotColour(0, std::nullopt, juce::Colours::hotpink.getARGB());
         }},
        {"move",
         [](ListRig& r) {
             r.map.onGestureStart(MorphMap::Gesture::Dot);
             r.map.onDotMoved(1, 0.7f, 0.3f);
             r.map.onDotMoved(1, 0.6f, 0.2f);
             r.map.onGestureEnd(MorphMap::Gesture::Dot);
         }},
        {"ring", [](ListRig& r) {
             r.map.onGestureStart(MorphMap::Gesture::Cursor);
             r.map.onCursorMoved(0.8f, 0.3f);
             r.map.onCursorMoved(0.9f, 0.2f);
             r.map.onGestureEnd(MorphMap::Gesture::Cursor);
         }}};
    for (const auto& [name, edit] : edits) {
        ListRig rig;
        const auto before = rig.json();
        edit(rig);
        const auto after = rig.json();
        EXPECT_NE(after, before) << name;
        ASSERT_TRUE(rig.undoStep()) << name;
        EXPECT_EQ(rig.json(), before) << name;
        EXPECT_FALSE(rig.undo.canUndo()) << name << " made more than one step";
        ASSERT_TRUE(rig.redoStep()) << name;
        EXPECT_EQ(rig.json(), after) << name;
    }
}

TEST(SnapshotListAdapter, ACopyKeepsItsSourcesValuesAndANewOneTakesTheKnobs) {
    ListRig rig;
    const auto wet = rig.snapshots().list()[1].values;
    ASSERT_EQ(rig.controller->duplicateShape(1), 2);
    EXPECT_EQ(rig.snapshots().list()[2].values, wet);
    EXPECT_NE(rig.snapshots().list()[2].id, rig.snapshots().list()[1].id);

    const float mix = synth::shownValueOf(rig.param("mix"));
    const int added = rig.controller->addShapeAt(0.3f, 0.9f);
    ASSERT_GE(added, 0);
    const auto& params = rig.snapshots().params();
    const auto at = std::find(params.begin(), params.end(), &rig.param("mix")) - params.begin();
    EXPECT_NEAR(rig.snapshots().list()[(size_t)added].values[(size_t)at], mix, 1.0e-4f);
    EXPECT_EQ(rig.names()[added], "Snapshot 1") << "the lowest number not in use";
}

TEST(SnapshotListAdapter, TwoSnapshotsNeverShareAName) {
    ListRig rig;
    rig.controller->renameShape(1, "Dry");
    EXPECT_EQ(rig.names(), juce::StringArray({"Dry", "Dry 2"}));
}

TEST(SnapshotListAdapter, TheLastDotMayGoAndItsRemovalIsTheHooksOwnStep) {
    ListRig rig;
    int hookCalls = 0;
    rig.adapter->removeAll = [&] {
        ++hookCalls;
        rig.undo.recordStructuralChange(rig.engine.getGraph(), [&] { rig.snapshots().setList({}); });
    };
    ASSERT_TRUE(rig.controller->deleteShape(0));
    EXPECT_FALSE(rig.adapter->hasCursor()) << "one snapshot has nothing to blend";
    EXPECT_EQ(hookCalls, 0);
    ASSERT_TRUE(rig.map.canDeleteDot());
    ASSERT_TRUE(rig.controller->deleteShape(0));
    EXPECT_EQ(hookCalls, 1);
    EXPECT_TRUE(rig.snapshots().isEmpty());
    EXPECT_EQ(rig.map.getNumDots(), 0);

    ASSERT_TRUE(rig.undoStep());
    EXPECT_EQ(rig.names(), juce::StringArray({"Wet"}));
    ASSERT_TRUE(rig.undoStep());
    EXPECT_EQ(rig.names(), juce::StringArray({"Dry", "Wet"}));
    EXPECT_FALSE(rig.undo.canUndo());
}

TEST(SnapshotListAdapter, ARingDragWithDepthOnIsOneStepWithTheWheelTurningZ) {
    ListRig rig;
    rig.param(synth::kSnap3DParamId).setValueNotifyingHost(1.0f);
    rig.controller->refresh();
    const auto before = rig.json();
    rig.map.onGestureStart(MorphMap::Gesture::Cursor);
    rig.map.onCursorMoved(0.8f, 0.3f);
    rig.map.onDepthMoved(0.9f);
    rig.map.onCursorMoved(0.7f, 0.1f);
    rig.map.onGestureEnd(MorphMap::Gesture::Cursor);
    EXPECT_NEAR(rig.snapshots().restingRing()[2], 0.9f, 1.0e-3f);
    ASSERT_TRUE(rig.undoStep());
    EXPECT_EQ(rig.json(), before);
    EXPECT_FALSE(rig.undo.canUndo());
}
