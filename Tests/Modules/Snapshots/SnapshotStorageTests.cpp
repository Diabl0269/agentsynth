// Where snapshots are stored, who may write them, and what an unreadable value turns into.
#include "AI/AIIntegrationService/AIIntegrationService.h"
#include "AppUndoManager.h"
#include "Modules/Snapshots/RestingValue.h"
#include "PatchDocument.h"
#include "ProjectBundle.h"
#include "SnapshotTestRig.h"
#include "SnippetManager.h"
#include <limits>

using namespace snapshot_test;
using synth::AIStateMapper;
using synth::ModuleSnapshot;

namespace {

ModuleBase* onlyDelay(juce::AudioProcessorGraph& graph) {
    for (auto* n : graph.getNodes())
        if (auto* m = dynamic_cast<ModuleBase*>(n->getProcessor()); m != nullptr && m->getSnapshots() != nullptr)
            if (m->getModuleType() == ModuleType::Delay)
                return m;
    return nullptr;
}

juce::var delayNode(const juce::var& patch) {
    for (const auto& n : *patch["nodes"].getArray())
        if (n["type"].toString() == "Delay")
            return n;
    return {};
}

juce::String modelView(juce::AudioProcessorGraph& graph) {
    return juce::JSON::toString(AIStateMapper::graphToJSON(graph, /*forModel=*/true));
}

} // namespace

TEST(SnapshotStorageTest, ListKeptOutAndRingRoundTrip) {
    Rig rig(false);
    auto& snapshots = rig.snapshots();
    snapshots.setKeptOut({"pan"});
    rig.param("snap3D").setValueNotifyingHost(1.0f);
    rig.param("snapZ").setValueNotifyingHost(0.2f);
    const auto text = rig.json();

    Rig again(juce::JSON::parse(text));
    EXPECT_EQ(again.snapshots().list(), snapshots.list());
    EXPECT_EQ(again.snapshots().keptOut(), snapshots.keptOut());
    EXPECT_EQ(again.snapshots().restingRing(), snapshots.restingRing());
    EXPECT_TRUE(again.snapshots().is3D());
    EXPECT_EQ(again.json(), text);

    // The plugin host's own state blob carries them too.
    juce::MemoryBlock state;
    rig.delay().getStateInformation(state);
    auto fresh = AIStateMapper::createModule("Delay");
    fresh->setStateInformation(state.getData(), (int)state.getSize());
    const auto* restored = synth::snapshotsOf(fresh.get());
    ASSERT_NE(restored, nullptr);
    EXPECT_EQ(restored->list(), snapshots.list());
    EXPECT_EQ(restored->keptOut(), snapshots.keptOut());
    EXPECT_EQ(restored->restingRing(), snapshots.restingRing());
}

TEST(SnapshotStorageTest, UntrustedInputIsRefusedAndNeverApplied) {
    const auto patch = juce::JSON::parse(patchJson(false));
    juce::AudioProcessorGraph graph;
    const auto verdict = AIStateMapper::validatePatch(patch, graph, true, /*trusted=*/false);
    EXPECT_FALSE(verdict.ok);
    EXPECT_EQ(verdict.error, synth::PatchValidationError::SnapshotsNotAllowed);
    EXPECT_TRUE(AIStateMapper::validatePatch(patch, graph, true, /*trusted=*/true).ok);

    AIStateMapper::applyJSONToGraph(patch, graph, true, /*trusted=*/false);
    if (const auto* delay = onlyDelay(graph))
        EXPECT_FALSE(delay->hasSnapshots());
}

// The model works on what the module rests at. Its edit goes where a hand's would, and the ring stays the user's.
TEST(SnapshotStorageTest, AModelSeesAndEditsTheRestingValuesOnly) {
    Rig rig(true);
    auto& graph = rig.engine.getGraph();
    const auto seen = modelView(graph);
    EXPECT_FALSE(seen.contains("\"snapshots\""));
    EXPECT_FALSE(seen.contains("\"snapX\""));
    rig.driver->renderBlocks(11);
    EXPECT_EQ(modelView(graph), seen) << "the LFO on the ring leaked into the model's view";
    EXPECT_FALSE(juce::JSON::toString(AIStateMapper::getPatchSchema()).contains("snapX"));

    const auto id = juce::String((int)rig.node(kDelayUuid)->nodeID.uid);
    const auto edit = juce::JSON::parse(R"({"nodes":[{"id":)" + id +
                                        R"(,"type":"Delay","params":{"mix":0.9,"snapX":0.0}}],"connections":[]})");
    const float ring = rig.param("snapX").getValue();
    rig.param("snapX").setValueNotifyingHost(1.0f); // on "Wet", so its value is what is heard
    ASSERT_TRUE(AIStateMapper::applyJSONToGraph(edit, graph, /*clearExisting=*/false, /*trusted=*/false));
    EXPECT_EQ(rig.param("snapX").getValue(), 1.0f);
    EXPECT_NE(ring, 1.0f);
    EXPECT_EQ(rig.snapshots().list().size(), 2u);
    EXPECT_FLOAT_EQ(rig.snapshots().list()[1].values[2], 0.9f);
    EXPECT_FLOAT_EQ(rig.snapshots().list()[0].values[2], 0.0f);
    EXPECT_NEAR(synth::restingValueOf(rig.param("mix")), 0.9f, 2e-4f);
}

TEST(SnapshotStorageTest, AModelRepeatingWhatItWasShownChangesNoSnapshot) {
    Rig rig(true); // the ring rests halfway, so every blended value is between the two snapshots
    auto& graph = rig.engine.getGraph();
    const auto before = rig.snapshots().list();
    auto* echo = new juce::DynamicObject();
    echo->setProperty("id", (int)rig.node(kDelayUuid)->nodeID.uid);
    echo->setProperty("type", "Delay");
    echo->setProperty("params", delayNode(AIStateMapper::graphToJSON(graph, /*forModel=*/true))["params"]);
    auto* patch = new juce::DynamicObject();
    patch->setProperty("nodes", juce::Array<juce::var>{juce::var(echo)});
    patch->setProperty("connections", juce::Array<juce::var>());
    ASSERT_TRUE(AIStateMapper::applyJSONToGraph(juce::var(patch), graph, /*clearExisting=*/false, /*trusted=*/false));
    EXPECT_EQ(rig.snapshots().list(), before);
}

// The project file passes the validator untrusted before it is applied, so this covers what a direct apply does not.
TEST(SnapshotStorageTest, AProjectFileKeepsSnapshotsCableAndRestingValues) {
    Rig rig(true);
    rig.driver->renderBlocks(7);
    const auto dir = juce::File::createTempFile("snapshots");
    synth::TimelineDoc timeline;
    synth::PatchDocument patchDocument;
    synth::MacroSet macros;
    synth::MidiRemoteProjectDoc midiRemote;
    const auto saved =
        synth::ProjectBundle::save(dir, rig.engine.getGraph(), timeline, patchDocument, macros, midiRemote);
    ASSERT_TRUE(saved.ok) << saved.message;

    Rig opened(false);
    const auto loaded =
        synth::ProjectBundle::load(dir, opened.engine.getGraph(), timeline, patchDocument, macros, midiRemote);
    dir.deleteRecursively();
    ASSERT_TRUE(loaded.ok) << loaded.message;
    EXPECT_EQ(opened.snapshots().list(), rig.snapshots().list());
    for (const auto* p : rig.snapshots().params())
        EXPECT_NEAR(synth::restingValueOf(opened.param(p->paramID)), synth::restingValueOf(*p), 1e-6f) << p->paramID;
    int intoSnapX = 0;
    for (const auto& c : opened.engine.getGraph().getConnections())
        if (c.destination.nodeID == opened.node(kDelayUuid)->nodeID &&
            c.destination.channelIndex == opened.snapshots().channelFor(0))
            ++intoSnapX;
    EXPECT_EQ(intoSnapX, 1);
}

TEST(SnapshotStorageTest, ACableIntoAHiddenSnapJackIsNotMade) {
    auto patch = juce::JSON::parse(patchJson(true));
    delayNode(patch).getDynamicObject()->removeProperty("snapshots");
    patch["connections"].getArray()->add(juce::JSON::parse(R"({"src": 4, "srcPort": 0, "dst": 2, "dstPort": 8})"));
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(AIStateMapper::applyJSONToGraph(patch, graph, true, true));
    for (const auto& c : graph.getConnections())
        EXPECT_FALSE(c.destination.channelIndex >= 7 &&
                     graph.getNodeForId(c.destination.nodeID)->getProcessor() == onlyDelay(graph));
}

TEST(SnapshotStorageTest, WhateverIsStoredReadsAsSomethingSafe) {
    auto delay = AIStateMapper::createModule("Delay");
    auto& snapshots = *synth::snapshotsOf(delay.get());
    snapshots.fromVar(
        juce::JSON::parse(R"({"version": 9, "keptOut": ["mix", "nope", 4], "items": [
        "text", 3, {"name": ")" +
                          juce::String::repeatedString("n", 500) +
                          R"(", "colourIndex": 1e9, "position": [-4, 7], "values": {"mix": 8, "time": "x", "ghost": 1}},
        {"position": "no", "values": 5}]})"));
    ASSERT_EQ(snapshots.list().size(), 2u);
    const auto& s = snapshots.list()[0];
    EXPECT_EQ(s.name.length(), 64);
    EXPECT_GE(s.colourIndex, 0);
    EXPECT_LT(s.colourIndex, 64);
    EXPECT_EQ(s.position, (std::array<float, 3>{0.0f, 1.0f, 0.5f}));
    EXPECT_EQ(s.values.size(), snapshots.params().size());
    EXPECT_EQ(s.values[2], 1.0f);
    EXPECT_EQ(s.values[0], findParameterByID(delay.get(), "time")->getDefaultValue());
    EXPECT_EQ(snapshots.keptOut(), juce::StringArray{"mix"});

    ModuleSnapshot odd;
    odd.position = {std::numeric_limits<float>::quiet_NaN(), 0.0f, 0.0f};
    odd.values = {std::numeric_limits<float>::infinity()};
    snapshots.setList(std::vector<ModuleSnapshot>(100, odd));
    EXPECT_EQ(snapshots.list().size(), 64u);
    EXPECT_EQ(snapshots.list()[0].position[0], 0.5f);
    EXPECT_LE(snapshots.list()[0].values[0], 1.0f);

    for (const char* junk : {"[]", "4", "{\"items\": {}}"}) {
        snapshots.fromVar(juce::JSON::parse(junk));
        EXPECT_TRUE(snapshots.isEmpty()) << junk;
    }
}

TEST(SnapshotStorageTest, ACopyAndASnippetFileCarryThemWithTheirCables) {
    Rig rig(true);
    auto& graph = rig.engine.getGraph();
    const std::vector<juce::AudioProcessorGraph::NodeID> both{rig.node(kDelayUuid)->nodeID, rig.node(kLfoUuid)->nodeID};
    for (const bool inApp : {true, false}) {
        SCOPED_TRACE(inApp ? "clipboard" : "file");
        const auto snippet = synth::SnippetManager::extractSnippet(graph, both, "Copy", inApp);
        juce::AudioProcessorGraph target;
        ASSERT_EQ(synth::SnippetManager::insertSnippet(juce::JSON::parse(juce::JSON::toString(snippet)), target, {0, 0},
                                                       inApp)
                      .size(),
                  2u);
        const auto* copy = onlyDelay(target);
        ASSERT_NE(copy, nullptr);
        EXPECT_EQ(copy->getSnapshots()->list(), rig.snapshots().list());
        bool cabled = false;
        for (const auto& c : target.getConnections())
            cabled = cabled || (c.destination.channelIndex == 7 &&
                                target.getNodeForId(c.destination.nodeID)->getProcessor() == copy);
        EXPECT_TRUE(cabled) << "the cable into Snap X was lost";
    }
}

// The first add is one step: undoing it leaves the module as it was, with no snapshot data and no Snap jacks.
TEST(SnapshotStorageTest, UndoingTheFirstAddRestoresAnUntouchedModule) {
    auto patch = juce::JSON::parse(patchJson(false));
    delayNode(patch).getDynamicObject()->removeProperty("snapshots");
    delayNode(patch).getDynamicObject()->removeProperty("params");
    Rig rig(patch);
    const auto untouched = rig.json();
    const int jacks = rig.delay().getVisibleInputPortCount();
    AppUndoManager undo;
    undo.recordStructuralChange(rig.engine.getGraph(),
                                [&] { rig.snapshots().setList({rig.snapshots().capture("First")}); });
    const auto added = rig.json();
    EXPECT_NE(added, untouched);
    EXPECT_EQ(rig.delay().getVisibleInputPortCount(), jacks + 3);
    rig.driver->renderBlocks(3);
    ASSERT_TRUE(undo.getUndoManager().undo());
    EXPECT_EQ(rig.json(), untouched);
    EXPECT_EQ(rig.delay().getVisibleInputPortCount(), jacks);
    ASSERT_TRUE(undo.getUndoManager().redo());
    EXPECT_EQ(rig.json(), added);
}

TEST(SnapshotStorageTest, AKnobEditGoesToTheSelectedSnapshotElseTheNearest) {
    Rig rig(false);
    auto& mix = rig.param("mix");
    auto& list = rig.snapshots().list();
    const int generation = rig.snapshots().generation();
    rig.param("snapX").setValueNotifyingHost(0.8f);
    mix.setValueNotifyingHost(0.7f);
    EXPECT_FLOAT_EQ(list[1].values[2], 0.7f);
    EXPECT_FLOAT_EQ(list[0].values[2], 0.0f);
    rig.snapshots().setSelected(0);
    mix.setValueNotifyingHost(0.25f);
    EXPECT_FLOAT_EQ(list[0].values[2], 0.25f);
    EXPECT_FLOAT_EQ(list[1].values[2], 0.7f);
    EXPECT_GT(rig.snapshots().generation(), generation);
    {
        const synth::ModuleSnapshots::ScopedRestore restore(&rig.snapshots());
        mix.setValueNotifyingHost(0.1f);
    }
    EXPECT_FLOAT_EQ(list[0].values[2], 0.25f);
    rig.snapshots().setSelected(99);
    EXPECT_EQ(rig.snapshots().selected(), -1);
}

// "Save where the knobs are now, change them, then save again": the change belongs to the second snapshot. One alone
// drives nothing and takes no edit, or both would hold the same values and the ring would do nothing.
TEST(SnapshotStorageTest, OneSnapshotLeavesTheKnobsFreeSoASecondCanDiffer) {
    auto patch = juce::JSON::parse(patchJson(false));
    delayNode(patch).getDynamicObject()->removeProperty("snapshots");
    Rig rig(patch);
    auto& snapshots = rig.snapshots();
    auto& mix = rig.param("mix");
    const auto turnTo = [&](float to) {
        mix.beginChangeGesture();
        mix.setValueNotifyingHost(to);
        rig.driver->renderBlocks(4);
        mix.endChangeGesture();
        rig.driver->renderBlocks(100); // past the wait and the glide back
    };
    turnTo(0.2f);
    snapshots.setList({snapshots.capture("Snapshot 1")});
    snapshots.setSelected(0);
    turnTo(0.8f);
    EXPECT_FLOAT_EQ(mix.getValue(), 0.8f) << "the lone snapshot pulled the knob back";
    EXPECT_FLOAT_EQ(synth::restingValueOf(mix), 0.8f);
    EXPECT_FLOAT_EQ(snapshots.list()[0].values[2], 0.2f) << "the turn was written into the first snapshot";
    EXPECT_EQ(snapshots.editTarget(), -1);

    auto list = snapshots.list();
    list.push_back(snapshots.capture("Snapshot 2"));
    list[0].position = {0.0f, 0.5f, 0.5f};
    list[1].position = {1.0f, 0.5f, 0.5f};
    snapshots.setList(list);
    EXPECT_FLOAT_EQ(snapshots.list()[1].values[2], 0.8f);
    rig.param("snapX").setValueNotifyingHost(0.0f);
    rig.driver->renderBlocks(4);
    EXPECT_NEAR(mix.getValue(), 0.2f, 1e-3f);

    // Back to one: the knobs stay where the blend rested and are free again.
    list = snapshots.list();
    list.erase(list.begin());
    snapshots.setList(list);
    rig.driver->renderBlocks(4);
    EXPECT_NEAR(mix.getValue(), 0.2f, 1e-3f);
    turnTo(0.6f);
    EXPECT_FLOAT_EQ(mix.getValue(), 0.6f);
    EXPECT_FLOAT_EQ(snapshots.list()[0].values[2], 0.8f);
}

TEST(SnapshotStorageTest, TheSelectionFollowsItsSnapshotAndAPickedColourIsKept) {
    Rig rig(false);
    auto& snapshots = rig.snapshots();
    auto list = snapshots.list();
    list.push_back(snapshots.capture("Third"));
    list[2].colour = 0xff336699u;
    snapshots.setList(list);
    snapshots.setSelected(2);
    list = snapshots.list();
    list.erase(list.begin());
    snapshots.setList(list);
    EXPECT_EQ(snapshots.selected(), 1) << "deleting an earlier snapshot moved the selection";

    snapshots.fromVar(juce::JSON::parse(juce::JSON::toString(snapshots.toVar())));
    EXPECT_EQ(snapshots.selected(), 1) << "an undo restore lost the selection";
    EXPECT_EQ(snapshots.list()[1].colour, 0xff336699u);
    EXPECT_FALSE(snapshots.list()[0].colour.has_value());

    list = snapshots.list();
    list.pop_back();
    snapshots.setList(list);
    EXPECT_EQ(snapshots.selected(), -1);
}
