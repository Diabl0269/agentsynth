// What a hosted plugin's snapshots store, and how they outlive an instance that is late, missing, asleep or another
// version of the plugin.
#include "HostedSnapshotRig.h"
#include <thread>

using namespace hosted_snapshot_test;
using synth::AIStateMapper;

TEST(HostedSnapshotStorageTest, TwoSnapshotsStoreOnlyWhatDiffers) {
    Rig rig(patch(false, {}));
    auto& snapshots = rig.snapshots();
    snapshots.setList({snapshots.capture("One")});
    EXPECT_TRUE(rig.hosted().differing().empty());
    rig.turn(kCutoff, 0.7f); // one snapshot leaves the knobs free
    EXPECT_FLOAT_EQ(rig.live(kCutoff), 0.7f);
    auto list = snapshots.list();
    list.push_back(snapshots.capture("Two"));
    list[0].position = {0.0f, 0.5f, 0.5f};
    list[1].position = {1.0f, 0.5f, 0.5f};
    snapshots.setList(list);
    EXPECT_EQ(rig.hosted().differing(), std::vector<juce::String>{"cutoff"});
    EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.2f);
    EXPECT_FLOAT_EQ(rig.stored(1, "cutoff"), 0.7f);
    EXPECT_FALSE(rig.snapshotText().contains("reso"));
}

TEST(HostedSnapshotStorageTest, OneSnapshotSavedAndReopenedStillKnowsItsValues) {
    juce::var saved;
    {
        Rig rig(patch(false, {}));
        rig.snapshots().setList({rig.snapshots().capture("One")});
        rig.turn(kCutoff, 0.7f);
        rig.turn(kReso, 0.9f);
        saved = rig.json();
    }
    Rig again(saved);
    EXPECT_FLOAT_EQ(again.live(kCutoff), 0.7f);
    auto list = again.snapshots().list();
    ASSERT_EQ(list.size(), 1u);
    list.push_back(again.snapshots().capture("Two"));
    list[0].position = {0.0f, 0.5f, 0.5f};
    list[1].position = {1.0f, 0.5f, 0.5f};
    again.snapshots().setList(list);
    EXPECT_FLOAT_EQ(again.stored(0, "cutoff"), 0.2f);
    EXPECT_FLOAT_EQ(again.stored(1, "cutoff"), 0.7f);
    EXPECT_FLOAT_EQ(again.stored(0, "reso"), 0.5f);
    EXPECT_FLOAT_EQ(again.stored(1, "reso"), 0.9f);
}

namespace {
/** A project with one snapshot at 0.2 / 0.5, saved with the plugin's knobs at 0.7 / 0.9. */
juce::var savedWithOneSnapshot() {
    Rig rig(patch(false, {}));
    rig.turn(kCutoff, 0.7f);
    rig.turn(kReso, 0.9f);
    rig.snapshots().setList({rig.snapshots().capture("One")});
    return rig.json();
}

void addSecond(Rig& rig) {
    auto list = rig.snapshots().list();
    ASSERT_EQ(list.size(), 1u);
    list.push_back(rig.snapshots().capture("Two"));
    list[0].position = {0.0f, 0.5f, 0.5f};
    list[1].position = {1.0f, 0.5f, 0.5f};
    rig.snapshots().setList(list);
}
} // namespace

// The plugin's values arrive after its load is done: they are what the snapshot left out, not a change since.
TEST(HostedSnapshotStorageTest, OneSnapshotReopenedWithAPluginThatRestoresLateKeepsItsValues) {
    const auto saved = savedWithOneSnapshot();
    ParamStatePlugin::restoresLate() = true;
    const juce::ScopeGuard restore{[] { ParamStatePlugin::restoresLate() = false; }};
    for (const bool all : {true, false}) {
        SCOPED_TRACE(all ? "several at once" : "one alone");
        Rig rig(saved);
        ASSERT_FLOAT_EQ(rig.live(kCutoff), 0.2f) << "not restored yet";
        if (!all) // the others already hold what was saved
            for (int i = 0; i < rig.plugin().getParameters().size(); ++i)
                if (i != kCutoff) {
                    rig.param(i).setValueNotifyingHost(rig.plugin().arriving[(size_t)i].second);
                    rig.hosted().collectEdits();
                }
        rig.plugin().finishRestoring();
        rig.hosted().collectEdits();
        rig.turn(kReso, 0.3f);
        addSecond(rig);
        EXPECT_EQ(rig.hosted().differing(), std::vector<juce::String>{"reso"});
        EXPECT_FLOAT_EQ(rig.stored(0, "reso"), 0.9f);
        EXPECT_FLOAT_EQ(rig.stored(1, "reso"), 0.3f);
    }
}

// Once the plugin has settled, a preset picked in its window is a change, and the snapshot keeps what it was saved
// with.
TEST(HostedSnapshotStorageTest, OneSnapshotReopenedKeepsItsValuesThroughALaterPreset) {
    Rig rig(savedWithOneSnapshot());
    HostedSnapshots::setSettleWindowMs(0);
    const juce::ScopeGuard restore{[] { HostedSnapshots::setSettleWindowMs(5000); }};
    rig.param(kCutoff).setValueNotifyingHost(0.1f);
    rig.param(kReso).setValueNotifyingHost(0.2f);
    addSecond(rig);
    EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.7f);
    EXPECT_FLOAT_EQ(rig.stored(1, "cutoff"), 0.1f);
    EXPECT_FLOAT_EQ(rig.stored(0, "reso"), 0.9f);
    EXPECT_FLOAT_EQ(rig.stored(1, "reso"), 0.2f);
}

TEST(HostedSnapshotStorageTest, PastTheCapParametersStayOnThePluginsKnobAndAreNamed) {
    constexpr int kExtra = HostedSnapshots::kMaxDriven + 5;
    std::vector<StubParamSpec> many;
    for (int i = 0; i < HostedSnapshots::kMaxDriven + kExtra; ++i)
        many.push_back({"p" + juce::String(i).paddedLeft('0', 4), "P", 0.5f});
    Rig rig(patch(false, {}), many);
    EXPECT_TRUE(rig.hosted().leftOut().isEmpty());
    auto low = rig.snapshots().capture("Low"), high = low;
    low.position = {0.0f, 0.5f, 0.5f};
    high.position = {1.0f, 0.5f, 0.5f};
    for (const auto& spec : many)
        high.plugin.set(spec.paramId, 0.9f);
    rig.snapshots().setList({low, high});
    EXPECT_EQ((int)rig.hosted().differing().size(), HostedSnapshots::kMaxDriven);
    ASSERT_EQ(rig.hosted().leftOut().size(), kExtra);
    EXPECT_EQ(rig.hosted().leftOut()[0], many[(size_t)HostedSnapshots::kMaxDriven].paramId);
    rig.ring(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(0), 0.9f, kFloor);
    EXPECT_FLOAT_EQ(rig.live(HostedSnapshots::kMaxDriven), 0.5f);

    Rig again(rig.json(), many);
    EXPECT_EQ(again.hosted().leftOut(), rig.hosted().leftOut()) << "still said after a reload";
}

TEST(HostedSnapshotStorageTest, AMissingPluginKeepsEverythingByteForByte) {
    Rig rig(patch(true));
    const auto saved = juce::JSON::parse(juce::JSON::toString(rig.json()));
    const auto stored = juce::JSON::toString(saved["nodes"]);

    synth::test::StubBackend missing;
    missing.resolves = false;
    synth::HostedPluginBackend::ScopedDefault scoped(&missing);
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    engine.initialise();
    ASSERT_TRUE(AIStateMapper::applyJSONToGraph(saved, engine.getGraph(), true, true));
    synth::test::flushMessageQueue();
    EXPECT_EQ(juce::JSON::toString(AIStateMapper::graphToJSON(engine.getGraph())["nodes"]), stored);
    engine.releaseFromHost();
    engine.shutdown();
}

TEST(HostedSnapshotStorageTest, TheSnapshotsBindWhenALateInstanceArrives) {
    Rig rig(patch(false, snapshotsJson(), 1.0f), specs(), /*wait=*/false);
    ASSERT_FALSE(rig.module().hasInstance());
    EXPECT_TRUE(rig.module().hasSnapshots());
    const auto text = rig.snapshotText();
    rig.render(3);
    rig.waitForPlugin();
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, kFloor) << "at its resting value before the first block";
    rig.ring(0.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(kCutoff), 0.125f, kFloor);
    EXPECT_EQ(rig.snapshotText(), text);
}

// Another version: one parameter is gone, the others sit at other places. By id each finds its own; the lost one's
// values wait for the version that has it.
TEST(HostedSnapshotStorageTest, AnotherVersionBindsByIdAndLosesNothing) {
    Rig rig(patch(false), {{"reso", "Resonance", 0.5f}, {"new", "New", 0.1f}, {"cutoff", "Cutoff", 0.2f}});
    const auto text = rig.snapshotText();
    rig.ring(1.0f);
    rig.render(4);
    EXPECT_NEAR(rig.live(2), 0.875f, kFloor);
    EXPECT_FLOAT_EQ(rig.live(0), 0.5f);
    EXPECT_FLOAT_EQ(rig.live(1), 0.1f);
    EXPECT_EQ(rig.snapshotText(), text);
}

// Nothing may keep a parameter of the freed instance. The opt-in ASAN and TSAN CI jobs see more here than a crash.
TEST(HostedSnapshotStorageTest, UnloadingWhilePlayingLeavesNothingBehind) {
    Rig rig(patch(true));
    std::atomic<bool> stop{false};
    std::atomic<int> blocks{0};
    std::thread audio([&] {
        while (!stop.load()) {
            rig.driver->renderBlocks(1);
            ++blocks;
        }
    });
    for (int round = 0; round < 6; ++round) {
        const int from = blocks.load();
        EXPECT_TRUE(synth::test::waitUntil([&] { return blocks.load() > from + 5; }));
        if (round % 2 == 0) {
            rig.module().suspendForSleep();
            EXPECT_EQ(rig.snapshots().list().size(), 2u);
            const int gone = blocks.load();
            EXPECT_TRUE(synth::test::waitUntil([&] { return blocks.load() > gone + 5; }));
            rig.module().resumeAfterSleep(rig.backend);
        } else {
            rig.module().unloadPlugin();
            EXPECT_FALSE(rig.module().hasSnapshots()) << "a plugin taken out takes its snapshots along";
            rig.module().loadPlugin(identity(), rig.backend);
        }
        EXPECT_TRUE(synth::test::waitUntil([&] { return rig.module().hasInstance(); }));
        if (rig.snapshots().list().empty()) {
            rig.snapshots().fromVar(juce::JSON::parse(snapshotsJson()));
        }
        EXPECT_TRUE(rig.hosted().drives("cutoff"));
    }
    stop = true;
    audio.join();
}

TEST(HostedSnapshotStorageTest, SleepAndWakeKeepTheSnapshotsAndTheirBlend) {
    Rig rig(patch(false));
    rig.render(4);
    rig.turn(kReso, 0.9f);
    const auto text = rig.snapshotText();
    ASSERT_TRUE(rig.module().suspendForSleep());
    EXPECT_EQ(rig.snapshotText(), text);
    const auto asleep = juce::JSON::toString(rig.nodeJson());
    rig.render(3);
    rig.module().resumeAfterSleep(rig.backend);
    rig.waitForPlugin();
    EXPECT_EQ(rig.snapshotText(), text);
    EXPECT_EQ(juce::JSON::toString(rig.nodeJson()["snapshots"]),
              juce::JSON::toString(juce::JSON::parse(asleep)["snapshots"]));
    rig.ring(1.0f);
    rig.render(80);
    EXPECT_NEAR(rig.live(kCutoff), 0.875f, kFloor);
}

// A Hosted Plugin node is refused for its type, before its snapshots are looked at. One that borrows the node's id
// under a type a model may use gets as far as the snapshot rule, and no further.
TEST(HostedSnapshotStorageTest, UntrustedSnapshotsAreRefused) {
    const std::pair<const char*, synth::PatchValidationError> cases[] = {
        {"Hosted Plugin", synth::PatchValidationError::InternalModuleNotAllowed},
        {"Delay", synth::PatchValidationError::SnapshotsNotAllowed}};
    for (const auto& [type, error] : cases) {
        SCOPED_TRACE(type);
        Rig rig(patch(false, {}));
        const auto json = juce::JSON::parse(R"({"mode": "merge", "nodes": [{"id": )" +
                                            juce::String((int)rig.node()->nodeID.uid) + R"(, "type": ")" + type +
                                            R"(", "snapshots": )" + snapshotsJson() + R"(}], "connections": []})");
        ASSERT_TRUE(json.isObject());
        auto& graph = rig.engine.getGraph();
        EXPECT_EQ(AIStateMapper::validatePatch(json, graph, false, /*trusted=*/false).error, error);
        const int nodes = graph.getNumNodes();
        AIStateMapper::applyJSONToGraph(json, graph, false, /*trusted=*/false);
        EXPECT_EQ(graph.getNumNodes(), nodes);
        EXPECT_FALSE(rig.module().hasSnapshots());
    }
}

// The Snap jacks sit at 64 to 66, which the app's own files may name and a model may not, on any module.
TEST(HostedSnapshotStorageTest, AModelsPatchCannotNameASnapJackByNumber) {
    for (const int port : {16, 64, 65, 66, 67}) { // 16, a modulation input, is the control
        for (const bool modulation : {false, true}) {
            SCOPED_TRACE(juce::String(port) + (modulation ? " modulation" : " cable"));
            Rig rig(patch(false));
            const auto text = juce::String(
                R"({"mode": "merge", "nodes": [{"id": 90, "type": "LFO"}], "connections": [CABLE], "modulations": [MOD]})");
            const auto id = juce::String((int)rig.node()->nodeID.uid);
            const auto json = juce::JSON::parse(
                text.replace("CABLE", modulation ? juce::String()
                                                 : R"({"src": 90, "srcPort": 0, "dst": )" + id + R"(, "dstPort": )" +
                                                       juce::String(port) + "}")
                    .replace("MOD", modulation ? R"({"source": 90, "sourcePort": 0, "dest": )" + id +
                                                     R"(, "destPort": )" + juce::String(port) + R"(, "amount": 0.5})"
                                               : juce::String()));
            ASSERT_TRUE(json.isObject());
            const auto verdict = AIStateMapper::validatePatch(json, rig.engine.getGraph(), false, /*trusted=*/false);
            EXPECT_EQ(verdict.ok, port == 16) << verdict.message;
            if (port != 16)
                EXPECT_EQ(verdict.error, modulation ? synth::PatchValidationError::ModulationInvalidPort
                                                    : synth::PatchValidationError::ConnectionInvalidPort);
            if (port < 67)
                EXPECT_TRUE(AIStateMapper::validatePatch(json, rig.engine.getGraph(), false, /*trusted=*/true).ok);
        }
    }
}

// A card that never used snapshots saves what it saved before the feature: no new key, and no ring.
TEST(HostedSnapshotStorageTest, ACardWithoutSnapshotsSavesNothingNew) {
    Rig rig(patch(false, {}));
    rig.turn(kCutoff, 0.6f);
    const auto text = juce::JSON::toString(rig.nodeJson());
    for (const char* word : {"snap", "leftOut", "\"plugin\""})
        EXPECT_FALSE(text.contains(word)) << word;
    rig.snapshots().setList({rig.snapshots().capture("One")});
    rig.snapshots().setList({});
    EXPECT_EQ(juce::JSON::toString(rig.nodeJson()), text) << "and none are left behind once they are gone";
}

// Damaged or hostile text reads as something safe.
TEST(HostedSnapshotStorageTest, WhateverIsStoredReadsAsSomethingSafe) {
    Rig rig(patch(false, R"({"version": 1, "items": [
        {"name": "A", "position": [0, 0.5, 0.5], "values": {}, "plugin": {"cutoff": -4, "reso": "loud"}},
        {"name": "B", "position": [1, 0.5, 0.5], "values": {}, "plugin": {"cutoff": 1e30, "bypass": 1, "locked": 1}},
        {"name": "C", "position": [1, 0.9, 0.5], "values": {}, "plugin": [1, 2]}], "leftOut": 7})"));
    ASSERT_EQ(rig.snapshots().list().size(), 3u);
    EXPECT_FLOAT_EQ(rig.stored(0, "cutoff"), 0.0f);
    EXPECT_FLOAT_EQ(rig.stored(1, "cutoff"), 1.0f);
    EXPECT_FALSE(rig.hosted().drives("bypass"));
    EXPECT_FALSE(rig.hosted().drives("locked"));
    rig.render(4);
    EXPECT_TRUE(std::isfinite(rig.live(kCutoff)));
}
