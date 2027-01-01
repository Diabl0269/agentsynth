// The settings of notes that move the ring: where they are stored, who may write them, and what they do when the list
// changes.
#include "AppUndoManager.h"
#include "Modules/Snapshots/SnapshotRemoval.h"
#include "SnapshotNotesRig.h"
#include "SnippetManager.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"

using namespace snapshot_test;
using synth::AIStateMapper;

namespace {

constexpr const char* kNoiseUuid = "b0530000-0000-0000-0000-000000000001";

juce::AudioProcessorGraph::Node::Ptr addNoise(juce::AudioProcessorGraph& graph) {
    auto node = graph.addNode(AIStateMapper::createModule("Noise"));
    node->properties.set("uuid", kNoiseUuid);
    findParameterByID(node->getProcessor(), "poly")->setValueNotifyingHost(1.0f);
    auto& snapshots = *synth::snapshotsOf(node->getProcessor());
    snapshots.setList({snapshots.capture("A"), snapshots.capture("B"), snapshots.capture("C")});
    return node;
}

MorphPerNote handSettings() {
    MorphPerNote perNote;
    perNote.mode = MorphPerNote::Mode::ByHand;
    perNote.smoothness = 0.6f;
    perNote.keys[60] = 0;
    perNote.keys[62] = 1;
    perNote.keys[64] = 2;
    return perNote;
}

juce::String textOf(juce::AudioProcessorGraph& graph) {
    return juce::JSON::toString(AIStateMapper::graphToJSON(graph));
}

synth::ModuleSnapshots* firstSnapshots(juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* snapshots = synth::snapshotsOf(node->getProcessor()))
            return snapshots;
    return nullptr;
}

} // namespace

TEST(SnapshotNotesStorageTest, SettingsRoundTripAndOffSavesNothingNew) {
    juce::AudioProcessorGraph graph;
    auto node = addNoise(graph);
    auto& snapshots = *synth::snapshotsOf(node->getProcessor());
    const auto untouched = textOf(graph);
    EXPECT_FALSE(untouched.contains("perNote"));

    snapshots.setPerNote(handSettings());
    const auto text = textOf(graph);
    EXPECT_TRUE(text.contains("perNote"));
    juce::AudioProcessorGraph again;
    ASSERT_TRUE(AIStateMapper::applyJSONToGraph(juce::JSON::parse(text), again, true, true));
    ASSERT_NE(firstSnapshots(again), nullptr);
    EXPECT_EQ(firstSnapshots(again)->perNote(), handSettings());

    juce::MemoryBlock state;
    node->getProcessor()->getStateInformation(state);
    auto fresh = AIStateMapper::createModule("Noise");
    fresh->setStateInformation(state.getData(), (int)state.getSize());
    EXPECT_EQ(synth::snapshotsOf(fresh.get())->perNote(), handSettings());

    snapshots.setPerNote({});
    EXPECT_EQ(textOf(graph), untouched) << "Off must save byte for byte what it did before there were notes";
}

TEST(SnapshotNotesStorageTest, WhateverIsStoredReadsAsSomethingSafe) {
    auto noise = AIStateMapper::createModule("Noise");
    auto& snapshots = *synth::snapshotsOf(noise.get());
    snapshots.setPerNote(handSettings());
    EXPECT_EQ(snapshots.perNote(), MorphPerNote{}) << "there is nothing to move to without snapshots";
    snapshots.fromVar(juce::JSON::parse(R"({"version": 1, "items": [{"name": "A"}, {"name": "B"}], "perNote":
        {"version": 1, "mode": "byHand", "smoothness": 40, "keys": [[60, 1], [61, 2], [200, 0], [62, -4], "x"]}})"));
    EXPECT_EQ(snapshots.perNote().mode, MorphPerNote::Mode::ByHand);
    EXPECT_FLOAT_EQ(snapshots.perNote().smoothness, 1.0f);
    EXPECT_EQ(snapshots.perNote().keys[60], 1);
    EXPECT_EQ(snapshots.perNote().keys[61], MorphPerNote::kUnassigned) << "there is no third snapshot";
    EXPECT_EQ(snapshots.perNote().keys[62], MorphPerNote::kUnassigned);
    snapshots.fromVar(juce::JSON::parse(R"({"version": 1, "items": [{"name": "A"}], "perNote": "random"})"));
    EXPECT_EQ(snapshots.perNote(), MorphPerNote{});
}

TEST(SnapshotNotesStorageTest, UntrustedSettingsAreRefusedAndNeverApplied) {
    juce::AudioProcessorGraph graph;
    synth::snapshotsOf(addNoise(graph)->getProcessor())->setPerNote(handSettings());
    const auto patch = AIStateMapper::graphToJSON(graph);
    juce::AudioProcessorGraph target;
    EXPECT_EQ(AIStateMapper::validatePatch(patch, target, true, /*trusted=*/false).error,
              synth::PatchValidationError::SnapshotsNotAllowed);
    AIStateMapper::applyJSONToGraph(patch, target, true, /*trusted=*/false);
    if (const auto* snapshots = firstSnapshots(target))
        EXPECT_EQ(snapshots->perNote(), MorphPerNote{});
    EXPECT_FALSE(juce::JSON::toString(AIStateMapper::graphToJSON(graph, /*forModel=*/true)).contains("perNote"));
}

TEST(SnapshotNotesStorageTest, AKeyStaysWithItsSnapshotWhenTheListChanges) {
    juce::AudioProcessorGraph graph;
    auto& snapshots = *synth::snapshotsOf(addNoise(graph)->getProcessor());
    snapshots.setPerNote(handSettings());
    auto list = snapshots.list();
    std::rotate(list.begin(), list.begin() + 1, list.end()); // B C A
    snapshots.setList(list);
    EXPECT_EQ(snapshots.perNote().keys[60], 2);
    EXPECT_EQ(snapshots.perNote().keys[62], 0);
    EXPECT_EQ(snapshots.perNote().keys[64], 1);

    list = snapshots.list();
    list.erase(list.begin()); // C A
    snapshots.setList(list);
    EXPECT_EQ(snapshots.perNote().keys[60], 1);
    EXPECT_EQ(snapshots.perNote().keys[62], MorphPerNote::kUnassigned) << "its snapshot is gone";
    EXPECT_EQ(snapshots.perNote().keys[64], 0);
    EXPECT_EQ(snapshots.perNote().mode, MorphPerNote::Mode::ByHand);

    snapshots.setList({});
    EXPECT_EQ(snapshots.perNote(), MorphPerNote{});
}

TEST(SnapshotNotesStorageTest, UndoRestoresSettingsAndRemovedCables) {
    juce::AudioProcessorGraph graph;
    auto noise = addNoise(graph);
    auto oscillator = graph.addNode(AIStateMapper::createModule("Oscillator"));
    synth::TimelineDoc doc;
    AppUndoManager undo;
    const auto before = textOf(graph);
    undo.recordStructuralChange(graph, [&] { synth::snapshotsOf(noise->getProcessor())->setPerNote(handSettings()); });
    const auto edited = textOf(graph);
    EXPECT_NE(edited, before);
    ASSERT_TRUE(undo.getUndoManager().undo());
    EXPECT_EQ(textOf(graph), before);
    ASSERT_TRUE(undo.getUndoManager().redo());
    EXPECT_EQ(textOf(graph), edited);

    const auto noiseId = noise->nodeID;
    const int pitch = synth::snapshotsOf(graph.getNodeForId(noiseId)->getProcessor())->addedPitchChannel();
    for (int v = 0; v < 8; ++v)
        ASSERT_TRUE(graph.addConnection({{oscillator->nodeID, v}, {noiseId, pitch + v}}));
    const auto cabled = textOf(graph);
    ASSERT_TRUE(undo.recordCombinedChange(graph, doc, [&] { synth::removeAllSnapshots(graph, doc, noiseId); }));
    for (const auto& c : graph.getConnections())
        EXPECT_FALSE(c.destination.nodeID == noiseId && c.destination.channelIndex >= pitch);
    ASSERT_TRUE(undo.getUndoManager().undo());
    EXPECT_EQ(textOf(graph), cabled) << "the settings and the cables into Pitch come back in one step";
}

TEST(SnapshotNotesStorageTest, ACopyCarriesTheSettings) {
    juce::AudioProcessorGraph graph;
    auto noise = addNoise(graph);
    synth::snapshotsOf(noise->getProcessor())->setPerNote(handSettings());
    for (const bool inApp : {true, false}) {
        const auto snippet = synth::SnippetManager::extractSnippet(graph, {noise->nodeID}, "Copy", inApp);
        juce::AudioProcessorGraph target;
        ASSERT_EQ(synth::SnippetManager::insertSnippet(juce::JSON::parse(juce::JSON::toString(snippet)), target, {0, 0},
                                                       inApp)
                      .size(),
                  1u);
        EXPECT_EQ(firstSnapshots(target)->perNote(), handSettings());
    }
}
