// A plugin's saved state is one opaque chunk that holds its live values. While the ring moves them, undo, comparison
// and the model's view must see the resting values, and nothing the user did may get lost behind a chunk kept for
// comparing.
#include "AppUndoManager.h"
#include "AudioEngine/GraphSnapshotCache.h"
#include "HostedSnapshotRig.h"
#include <set>

using namespace hosted_snapshot_test;
using synth::AIStateMapper;

namespace {

juce::String text(const juce::var& v) { return juce::JSON::toString(v); }

/** The file as saved, less the plugin's chunk, which a save always reads fresh. */
juce::String withoutChunk(Rig& rig) {
    auto json = juce::JSON::parse(text(rig.json()));
    for (auto& node : *json["nodes"].getArray())
        if (auto* state = node["state"].getDynamicObject())
            state->removeProperty("pluginState");
    return text(json);
}

/** A turn of the card's knob: its step covers the plugin's state too. */
void turnOnCard(AppUndoManager& undo, Rig& rig, int index, float value) {
    undo.captureBeforeState(rig.engine.getGraph());
    undo.gestureChangesPluginState(rig.engine.getGraph(), rig.node()->nodeID);
    rig.turn(index, value);
    undo.pushSnapshotFromCapture(rig.engine.getGraph());
}

template <typename Change>
void step(AppUndoManager& undo, Rig& rig, Change&& change) {
    undo.captureBeforeState(rig.engine.getGraph());
    change();
    undo.pushSnapshotFromCapture(rig.engine.getGraph());
}

} // namespace

TEST(HostedSnapshotRestingTest, CapturesUndoAndReloadIgnoreAnLfoOnTheRing) {
    Rig rig(patch(/*withLfo=*/true));
    rig.render(3);
    synth::GraphSnapshotCache cache;
    const juce::var first = cache.capture(rig.engine.getGraph());
    const auto resting = withoutChunk(rig);
    std::set<float> live;
    for (int i = 0; i < 50; ++i) {
        rig.render(3);
        live.insert(rig.live(kCutoff));
        const int reads = ParamStatePlugin::stateReads();
        const auto again = cache.capture(rig.engine.getGraph());
        EXPECT_LE(ParamStatePlugin::stateReads() - reads, 1) << "no more readings of the state than before";
        ASSERT_TRUE(synth::sameJson(first, again)) << "capture " << i;
        ASSERT_EQ(cache.lastRebuiltNodes(), 0) << "capture " << i;
        ASSERT_EQ(withoutChunk(rig), resting) << "capture " << i;
    }
    EXPECT_GT(live.size(), 25u) << "the LFO never moved the blend, so this proves nothing";
    EXPECT_GT(*live.rbegin() - *live.begin(), 0.2f);

    AppUndoManager undo;
    step(undo, rig, [&] { rig.render(7); });
    EXPECT_FALSE(undo.getUndoManager().canUndo()) << "a step that changes nothing leaves the project clean";

    rig.snapshots().setSelected(1);
    step(undo, rig, [&] {
        undo.gestureChangesPluginState(rig.engine.getGraph(), rig.node()->nodeID); // as the card's knob does
        rig.param(kDrive).beginChangeGesture();
        rig.param(kDrive).setValueNotifyingHost(0.375f);
        rig.render(5);
        rig.param(kDrive).endChangeGesture();
    });
    const auto edited = withoutChunk(rig);
    EXPECT_NE(edited, resting);
    for (int round = 0; round < 3; ++round) {
        rig.render(5);
        ASSERT_TRUE(undo.getUndoManager().undo());
        EXPECT_EQ(withoutChunk(rig), resting) << "undo " << round;
        rig.render(5);
        ASSERT_TRUE(undo.getUndoManager().redo());
        rig.render(5);
        EXPECT_EQ(withoutChunk(rig), edited) << "redo " << round;
    }
    EXPECT_FALSE(undo.getUndoManager().canRedo());

    Rig reloaded(juce::JSON::parse(text(rig.json())));
    EXPECT_EQ(withoutChunk(reloaded), edited);
    for (const auto& id : rig.hosted().differing())
        EXPECT_EQ(reloaded.hosted().restingValue(id), rig.hosted().restingValue(id)) << id;
    reloaded.render(9);
    EXPECT_EQ(withoutChunk(reloaded), edited);
}

// The chunk in the file was read mid-sweep. What the snapshots move rests where the ring rests all the same, also once
// they are gone.
TEST(HostedSnapshotRestingTest, AFileSavedMidSweepOpensAtRest) {
    Rig rig(patch(true));
    int blocks = 0;
    do
        rig.render();
    while (std::abs(rig.live(kCutoff) - 0.5f) < 0.1f && ++blocks < 200);
    ASSERT_LT(blocks, 200);
    Rig again(juce::JSON::parse(text(rig.json())));
    EXPECT_NEAR(again.live(kCutoff), 0.5f, 1e-5f);
    again.render(10);
    again.snapshots().setList({});
    again.render(4);
    EXPECT_NEAR(again.live(kCutoff), 0.5f, 1e-5f);
    EXPECT_NEAR(again.live(kDrive), 0.5f, 1e-5f);
}

TEST(HostedSnapshotRestingTest, EachChangeOfTheListUndoesExactly) {
    Rig rig(patch(false, {}));
    AppUndoManager undo;
    auto& snapshots = rig.snapshots();
    std::vector<juce::String> states{withoutChunk(rig)};
    const auto note = [&] { states.push_back(withoutChunk(rig)); };
    step(undo, rig, [&] { snapshots.setList({snapshots.capture("One")}); });
    note();
    turnOnCard(undo, rig, kCutoff, 0.7f);
    note();
    step(undo, rig, [&] {
        auto list = snapshots.list();
        list.push_back(snapshots.capture("Two"));
        list[0].position = {0.0f, 0.5f, 0.5f};
        list[1].position = {1.0f, 0.5f, 0.5f};
        snapshots.setList(list);
    });
    note();
    turnOnCard(undo, rig, kReso, 0.9f);
    note();
    step(undo, rig, [&] { snapshots.setKeptOut({"reso"}); });
    note();
    const int last = (int)states.size() - 1;
    for (int round = 0; round < 2; ++round) {
        for (int s = last - 1; s >= 0; --s) {
            ASSERT_TRUE(undo.getUndoManager().undo());
            rig.render(3);
            EXPECT_EQ(withoutChunk(rig), states[(size_t)s]) << "undo to " << s;
            EXPECT_FLOAT_EQ(rig.live(kReso), s == 4 ? 0.7f : 0.5f) << "undo to " << s;
        }
        EXPECT_FLOAT_EQ(rig.live(kCutoff), 0.2f);
        for (int s = 1; s <= last; ++s) {
            ASSERT_TRUE(undo.getUndoManager().redo());
            rig.render(3);
            EXPECT_EQ(withoutChunk(rig), states[(size_t)s]) << "redo to " << s;
        }
    }
}

// Turns in the plugin's own window are no undo steps. Undoing something else must not throw them away.
// One snapshot is stored as what differs from the plugin's values of that moment. A turn in the plugin's window is no
// step, so by the time the snapshot comes back the plugin may be elsewhere.
TEST(HostedSnapshotRestingTest, ALoneSnapshotKeepsItsValuesThroughUndoRedoAndReload) {
    juce::var saved;
    {
        Rig rig(patch(false, {}));
        rig.turn(kCutoff, 0.125f);
        AppUndoManager undo;
        auto& snapshots = rig.snapshots();
        step(undo, rig, [&] { snapshots.setList({snapshots.capture("One")}); });
        for (int round = 0; round < 2; ++round) {
            SCOPED_TRACE(round);
            rig.turn(kCutoff, round == 0 ? 0.875f : 0.6f);
            ASSERT_TRUE(undo.getUndoManager().undo());
            rig.render(3);
            EXPECT_FALSE(rig.module().hasSnapshots());
            rig.turn(kReso, round == 0 ? 0.8f : 0.1f);
            ASSERT_TRUE(undo.getUndoManager().redo());
            rig.render(3);
            ASSERT_EQ(snapshots.list().size(), 1u);
            EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.125f);
            EXPECT_FLOAT_EQ(rig.stored(0, "reso"), 0.5f);
        }
        EXPECT_FLOAT_EQ(rig.live(kCutoff), 0.6f) << "the turn in the window stays";
        saved = rig.json();
    }
    Rig again(saved);
    EXPECT_EQ(withoutChunk(again), [&] {
        Rig same(saved);
        return withoutChunk(same);
    }());
    AppUndoManager undo;
    auto& snapshots = again.snapshots();
    // Gone and back again after a reload, with the plugin turned in between.
    step(undo, again, [&] { snapshots.setList({}); });
    again.turn(kCutoff, 0.3f);
    again.turn(kReso, 0.3f);
    ASSERT_TRUE(undo.getUndoManager().undo());
    again.render(3);
    ASSERT_EQ(snapshots.list().size(), 1u);
    const auto text = again.snapshotText();
    auto list = snapshots.list();
    list.push_back(snapshots.capture("Two"));
    list[0].position = {0.0f, 0.5f, 0.5f};
    list[1].position = {1.0f, 0.5f, 0.5f};
    step(undo, again, [&] { snapshots.setList(list); });
    EXPECT_FLOAT_EQ(again.stored(0, "cutoff"), 0.125f);
    EXPECT_FLOAT_EQ(again.stored(1, "cutoff"), 0.3f);
    EXPECT_FLOAT_EQ(again.stored(0, "reso"), 0.5f);
    EXPECT_FLOAT_EQ(again.stored(1, "reso"), 0.3f);
    ASSERT_TRUE(undo.getUndoManager().undo());
    EXPECT_EQ(again.snapshotText(), text);
}

TEST(HostedSnapshotRestingTest, ALoneSnapshotStaysSmallAndTheSameThroughAReload) {
    Rig rig(patch(false, {}));
    rig.snapshots().setList({rig.snapshots().capture("One")});
    EXPECT_FALSE(rig.snapshotText().contains("cutoff")) << "nothing differs from the plugin yet";
    rig.turn(kCutoff, 0.7f);
    const auto text = rig.snapshotText();
    EXPECT_TRUE(text.contains("cutoff"));
    EXPECT_FALSE(text.contains("reso"));
    Rig again(rig.json());
    EXPECT_EQ(again.snapshotText(), text) << "as read";
    again.snapshots().setList({again.snapshots().list()[0]});
    EXPECT_EQ(again.snapshotText(), text) << "and once its values are known";
    again.turn(kReso, 0.9f);
    again.turn(kReso, 0.5f);
    EXPECT_EQ(again.snapshotText(), text);
}

TEST(HostedSnapshotRestingTest, UndoingAnotherStepKeepsAWindowEdit) {
    Rig rig(patch(false));
    AppUndoManager undo;
    rig.snapshots().setSelected(0);
    rig.render(4);
    step(undo, rig,
         [&] { findParameterByID(rig.node(kPluginUuid)->getProcessor(), "snapY")->setValueNotifyingHost(0.9f); });
    rig.turn(kCutoff, 0.3f);
    ASSERT_TRUE(undo.getUndoManager().undo());
    EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.3f);
}

// Hidden state has no parameter, and a plugin need not say that it changed. A save still gets it.
TEST(HostedSnapshotRestingTest, ASaveAndADeletedCardHoldThePluginsPresentState) {
    Rig rig(patch(true));
    rig.render(3);
    AppUndoManager undo;
    step(undo, rig, [&] { rig.render(3); });
    rig.plugin().hidden = 41;
    rig.render(3);
    Rig saved(juce::JSON::parse(text(rig.json())));
    EXPECT_EQ(saved.plugin().hidden, 41);
}

TEST(HostedSnapshotRestingTest, UndoingADeleteBringsThePresentStateBack) {
    Rig rig(patch(true));
    rig.render(3);
    AppUndoManager undo;
    step(undo, rig, [&] { rig.render(3); });
    rig.plugin().hidden = 42;
    rig.render(3);
    step(undo, rig, [&] { rig.engine.getGraph().removeNode(rig.node()->nodeID); });
    ASSERT_EQ(rig.node(), nullptr);
    ASSERT_TRUE(undo.getUndoManager().undo());
    ASSERT_NE(rig.node(), nullptr);
    rig.waitForPlugin();
    EXPECT_EQ(rig.plugin().hidden, 42);
    EXPECT_EQ(rig.snapshots().list().size(), 2u);
    EXPECT_TRUE(rig.hosted().drives("cutoff"));
}

TEST(HostedSnapshotRestingTest, TheModelSeesTheRestingValuesOnly) {
    Rig rig(patch(true));
    const auto view = [&] { return text(AIStateMapper::graphToJSON(rig.engine.getGraph(), /*forModel=*/true)); };
    const auto before = view();
    EXPECT_FALSE(before.contains("Bright"));
    for (int k = 0; k < 10; ++k) {
        rig.render(3);
        ASSERT_EQ(view(), before);
    }
}
