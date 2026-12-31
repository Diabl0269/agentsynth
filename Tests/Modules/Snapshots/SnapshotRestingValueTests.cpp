// A modulated snapshot ring rewrites a module's live parameters every block. Nothing that saves, undoes or compares may
// see those moving values: only what the module rests at.
#include "AppUndoManager.h"
#include "AudioEngine/GraphSnapshotCache.h"
#include "SnapshotTestRig.h"
#include <set>

using namespace snapshot_test;

TEST(SnapshotRestingValueTest, CapturesUndoAndReloadIgnoreAnLfoOnTheRing) {
    Rig rig(/*withLfo=*/true);
    auto& mix = rig.param("mix");
    ASSERT_EQ(rig.snapshots().list().size(), 2u);

    // 50 captures with audio running between them: one text, while the live parameter really moves.
    synth::GraphSnapshotCache cache;
    const juce::var first = cache.capture(rig.engine.getGraph());
    const auto text = juce::JSON::toString(first);
    std::set<float> live, rings;
    for (int i = 0; i < 50; ++i) {
        rig.driver->renderBlocks(3);
        live.insert(mix.getValue());
        rings.insert(rig.snapshots().currentRing()[0]);
        const auto again = cache.capture(rig.engine.getGraph());
        ASSERT_TRUE(synth::sameJson(first, again)) << "capture " << i;
        ASSERT_EQ(rig.json(), text) << "capture " << i;
        ASSERT_EQ(cache.lastRebuiltNodes(), 0) << "capture " << i;
    }
    EXPECT_GT(live.size(), 25u) << "the LFO never moved the blend, so this proves nothing";
    EXPECT_GT(*live.rbegin() - *live.begin(), 0.3f);
    EXPECT_GT(rings.size(), 25u);

    // A step that changes nothing is no step, so the project stays clean.
    AppUndoManager undo;
    undo.captureBeforeState(rig.engine.getGraph());
    rig.driver->renderBlocks(7);
    undo.pushSnapshotFromCapture(rig.engine.getGraph());
    EXPECT_FALSE(undo.getUndoManager().canUndo());

    // One knob edit is one step, and undo and redo land exactly on the two texts.
    undo.captureBeforeState(rig.engine.getGraph());
    auto& feedback = rig.param("feedback");
    rig.snapshots().setSelected(1);
    feedback.beginChangeGesture();
    feedback.setValueNotifyingHost(0.25f);
    rig.driver->renderBlocks(5);
    feedback.endChangeGesture();
    undo.pushSnapshotFromCapture(rig.engine.getGraph());
    const auto edited = rig.json();
    EXPECT_NE(edited, text);
    for (int round = 0; round < 3; ++round) {
        rig.driver->renderBlocks(5);
        ASSERT_TRUE(undo.getUndoManager().undo());
        EXPECT_EQ(rig.json(), text) << "undo " << round;
        rig.driver->renderBlocks(5);
        EXPECT_EQ(rig.json(), text) << "undo, then playing " << round;
        ASSERT_TRUE(undo.getUndoManager().redo());
        rig.driver->renderBlocks(5);
        EXPECT_EQ(rig.json(), edited) << "redo " << round;
    }
    EXPECT_FALSE(undo.getUndoManager().canRedo());

    // Save and reload, by text: the same resting values and the same file again.
    Rig reloaded(juce::JSON::parse(edited));
    for (auto* p : rig.snapshots().params()) {
        const auto before = rig.snapshots().restingValue(*p);
        const auto after = reloaded.snapshots().restingValue(reloaded.param(p->paramID));
        ASSERT_TRUE(before.has_value() && after.has_value()) << p->paramID;
        EXPECT_EQ(*before, *after) << p->paramID;
    }
    EXPECT_EQ(reloaded.json(), edited);
    reloaded.driver->renderBlocks(9);
    EXPECT_EQ(reloaded.json(), edited);
}
