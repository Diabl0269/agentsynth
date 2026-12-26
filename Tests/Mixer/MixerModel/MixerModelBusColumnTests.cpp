// MixerModelBusColumnTests.cpp (docs/mixer/sends-and-buses.md): how buildMixerSnapshot sees
// buses and sends. Headless, same bare AudioEngine/TimelineDoc/MacroSet rig as the rest of the
// MixerModel suite.
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MasterSplice.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Mixer/MixerSends/MixerBusHead.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "MixerModelTestFixture.h"

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;

ChannelStripModule* stripModule(juce::AudioProcessorGraph::Node* node) {
    return node != nullptr ? dynamic_cast<ChannelStripModule*>(node->getProcessor()) : nullptr;
}

const synth::MixerColumn* columnFor(const synth::MixerSnapshot& snapshot, NodeID id) {
    for (const auto& column : snapshot.columns)
        if (column.nodeId == id)
            return &column;
    return nullptr;
}

} // namespace

TEST(MixerModelBusColumnTests, BusColumnIsKindBusAndListsItsSourceStrips) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    synth::TimelineDoc doc;
    synth::MacroSet macros;

    const auto trackA = doc.addTrack(synth::TrackKind::Audio, "Drums");
    const auto trackB = doc.addTrack(synth::TrackKind::Audio, "Bass");
    const auto rigA = buildLinearChannelRigMMT(graph, doc, trackA);
    const auto rigB = buildLinearChannelRigMMT(graph, doc, trackB);
    juce::String busUuid;
    auto* bus = addPlainNodeMMT(graph, "Channel Strip", busUuid);
    ASSERT_NE(bus, nullptr);
    // A group bus: both tracks' strips feed it through their main legs.
    connectStereoMMT(graph, *rigA.strip, *bus);
    connectStereoMMT(graph, *rigB.strip, *bus);

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    ASSERT_EQ(snapshot.columns.size(), 3u);
    // Track-driven strips first, then the bus (the orphan-strip append already puts it there).
    EXPECT_EQ(snapshot.columns[0].kind, synth::MixerColumn::Kind::Strip);
    EXPECT_EQ(snapshot.columns[1].kind, synth::MixerColumn::Kind::Strip);

    const auto& busColumn = snapshot.columns[2];
    EXPECT_EQ(busColumn.kind, synth::MixerColumn::Kind::Bus)
        << "recognised structurally, with no isBus flag written anywhere";
    EXPECT_EQ(busColumn.nodeId, bus->nodeID);
    EXPECT_EQ(busColumn.name, "Bus 1") << "a bus has no feeding track to name it";
    EXPECT_FALSE(busColumn.linkedToTrack);
    ASSERT_EQ(busColumn.busSources.size(), 2u);
    EXPECT_EQ(busColumn.busSources[0], "Drums");
    EXPECT_EQ(busColumn.busSources[1], "Bass");
    EXPECT_TRUE(busColumn.feedingTracks.empty()) << "no track chip on a bus column";
    EXPECT_TRUE(busColumn.receivesFrom.empty()) << "a bus lists its feeders as busSources, not receivesFrom";
    EXPECT_TRUE(synth::isBusStrip(graph, bus->nodeID)) << "a legacy, unflagged group bus still classifies";
}

// A send from track A into track B's own channel used to flip B to Bus (dropping its link
// and renaming it "Bus 1"). A strip a track plays into stays that track's channel.
TEST(MixerModelBusColumnTests, ATrackChannelReceivingASendStaysALinkedTrackChannel) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    synth::TimelineDoc doc;
    synth::MacroSet macros;

    const auto trackA = doc.addTrack(synth::TrackKind::Audio, "Drums");
    const auto trackB = doc.addTrack(synth::TrackKind::Audio, "Bass");
    const auto rigA = buildLinearChannelRigMMT(graph, doc, trackA);
    const auto rigB = buildLinearChannelRigMMT(graph, doc, trackB);

    const auto plain = synth::buildMixerSnapshot(graph, doc, macros);
    const auto* plainB = columnFor(plain, rigB.strip->nodeID);
    ASSERT_NE(plainB, nullptr);
    EXPECT_EQ(plainB->kind, synth::MixerColumn::Kind::Strip) << "a plain track channel";
    EXPECT_TRUE(plainB->linkedToTrack);
    EXPECT_TRUE(plainB->receivesFrom.empty());

    ASSERT_EQ(synth::addSend(graph, rigA.strip->nodeID, rigB.strip->nodeID), 0);
    EXPECT_FALSE(synth::isBusStrip(graph, rigB.strip->nodeID));
    EXPECT_EQ(synth::sendTargetName(graph, nullptr, rigB.strip->nodeID), "Channel") << "never \"Bus N\"";

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    const auto* columnB = columnFor(snapshot, rigB.strip->nodeID);
    ASSERT_NE(columnB, nullptr);
    EXPECT_EQ(columnB->kind, synth::MixerColumn::Kind::Strip);
    EXPECT_TRUE(columnB->linkedToTrack) << "receiving a send never unlinks the track";
    EXPECT_EQ(columnB->name, "Bass");
    ASSERT_EQ(columnB->receivesFrom.size(), 1u);
    EXPECT_EQ(columnB->receivesFrom[0], "Drums");
    EXPECT_TRUE(columnB->busSources.empty());

    const auto* columnA = columnFor(snapshot, rigA.strip->nodeID);
    ASSERT_NE(columnA, nullptr);
    ASSERT_EQ(columnA->sends.size(), 1u);
    EXPECT_EQ(columnA->sends[0].targetName, "Bass") << "the send row names the track channel, not \"Bus 1\"";
    EXPECT_TRUE(columnA->receivesFrom.empty());
}

TEST(MixerModelBusColumnTests, AnEmptyNewBusStillClassifiesAsBus) {
    // A freshly added bus has no predecessors at all, so only the trusted flag can classify it --
    // which is exactly why the flag exists alongside the structural fallback.
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    synth::TimelineDoc doc;
    synth::MacroSet macros;

    juce::String uuid;
    auto* bus = addPlainNodeMMT(graph, "Channel Strip", uuid);
    ASSERT_NE(stripModule(bus), nullptr);

    EXPECT_EQ(synth::buildMixerSnapshot(graph, doc, macros).columns[0].kind, synth::MixerColumn::Kind::Strip)
        << "an unfed, unflagged strip is just an orphan channel";

    stripModule(bus)->setIsBus(true);
    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    ASSERT_EQ(snapshot.columns.size(), 1u);
    EXPECT_EQ(snapshot.columns[0].kind, synth::MixerColumn::Kind::Bus);
    EXPECT_EQ(snapshot.columns[0].name, "Bus 1");
    EXPECT_TRUE(snapshot.columns[0].busSources.empty());
}

TEST(MixerModelBusColumnTests, SendListMirrorsTheStripsActiveSlots) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    synth::TimelineDoc doc;
    synth::MacroSet macros;

    const auto track = doc.addTrack(synth::TrackKind::Audio, "Vocals");
    const auto rig = buildLinearChannelRigMMT(graph, doc, track);
    juce::String busUuid;
    auto* bus = addPlainNodeMMT(graph, "Channel Strip", busUuid);
    ASSERT_NE(stripModule(bus), nullptr);
    stripModule(bus)->setIsBus(true);

    ASSERT_EQ(synth::addSend(graph, rig.strip->nodeID, bus->nodeID), 0);
    ASSERT_EQ(synth::addSend(graph, rig.strip->nodeID, bus->nodeID), 1);
    ASSERT_TRUE(synth::removeSend(graph, rig.strip->nodeID, 0));
    stripModule(rig.strip)->setSendPreFader(1, true);

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    const auto* column = columnFor(snapshot, rig.strip->nodeID);
    ASSERT_NE(column, nullptr);
    ASSERT_EQ(column->sends.size(), 1u) << "the removed slot is gone, the higher one stays";
    EXPECT_EQ(column->sends[0].slot, 1) << "and keeps its own slot index, so it still names send2Level";
    EXPECT_TRUE(column->sends[0].preFader);
    EXPECT_EQ(column->sends[0].targetNodeId, bus->nodeID);
    EXPECT_EQ(column->sends[0].targetName, "Bus 1");

    // Cutting the cable on the canvas leaves the slot but not the target.
    graph.removeConnection({{rig.strip->nodeID, ChannelStripModule::sendLeftChannel(1)}, {bus->nodeID, 0}});
    const auto cut = synth::buildMixerSnapshot(graph, doc, macros);
    const auto* cutColumn = columnFor(cut, rig.strip->nodeID);
    ASSERT_NE(cutColumn, nullptr);
    ASSERT_EQ(cutColumn->sends.size(), 1u);
    EXPECT_EQ(cutColumn->sends[0].targetNodeId, NodeID{});
    EXPECT_EQ(cutColumn->sends[0].targetName, "No target");
}

TEST(MixerModelBusColumnTests, ABoxedBusTakesItsMacroName) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    synth::TimelineDoc doc;
    synth::MacroSet macros;

    juce::String busUuid;
    auto* bus = addPlainNodeMMT(graph, "Channel Strip", busUuid);
    ASSERT_NE(stripModule(bus), nullptr);
    stripModule(bus)->setIsBus(true);
    synth::Macro macro;
    macro.name = "Reverb Bus";
    macro.members = {busUuid};
    macros.add(macro);

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    ASSERT_EQ(snapshot.columns.size(), 1u);
    EXPECT_EQ(snapshot.columns[0].kind, synth::MixerColumn::Kind::Bus);
    EXPECT_EQ(snapshot.columns[0].name, "Reverb Bus") << "the macro name wins over the Bus N fallback";
}

// A bus created through "Add Bus" showed no insert rows and no EQ thumbnail.
// Root cause -- buildInsertsForColumn only ever walked FORWARD from a feeding track's source, and a
// bus has none, so it bailed out before ever looking at the EQ/Compressor buildBusChannel really
// built. This calls the same Core flow the button's MixerPanelComponent::createBus wraps
// (synth::buildBusChannel) directly -- headless, no GraphEditor/undo transaction needed to prove
// what the graph looks like afterward.
TEST(MixerModelBusColumnTests, ANewlyCreatedBusListsItsBypassedEqAndCompressorInSignalOrder) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    synth::TimelineDoc doc;
    synth::MacroSet macros;

    const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
    const auto channel = synth::buildBusChannel(graph, layout);
    ASSERT_NE(channel.strip, nullptr) << "buildBusChannel must succeed with a fresh graph";

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    ASSERT_EQ(snapshot.columns.size(), 1u);
    const auto& busColumn = snapshot.columns[0];
    EXPECT_EQ(busColumn.kind, synth::MixerColumn::Kind::Bus);
    EXPECT_TRUE(busColumn.feedingTracks.empty()) << "a bus has no feeding track to walk forward from";

    ASSERT_EQ(busColumn.inserts.size(), 3u) << "the bypassed Gate -> EQ -> Compressor chain must show up";
    EXPECT_EQ(busColumn.inserts[0].name, "Gate");
    EXPECT_TRUE(busColumn.inserts[0].bypassed);
    EXPECT_EQ(busColumn.inserts[1].name, "Parametric EQ");
    EXPECT_TRUE(busColumn.inserts[1].bypassed);
    EXPECT_EQ(busColumn.inserts[2].name, "Compressor");
    EXPECT_TRUE(busColumn.inserts[2].bypassed);
    EXPECT_TRUE(busColumn.insertChainIsLinear) << "no send is wired in yet -- nothing branches";
    EXPECT_EQ(busColumn.sourceNodeId, NodeID{}) << "a bus's own chain has no external source";
}

// A send lands on the head of the bus's own chain, whose input channels are the ones an insert's own output
// would land on (docs/mixer/sends-and-buses.md D2) -- so without the ChannelStripModule-predecessor exclusion, a wired
// send would either misclassify the bus's own chain as "branching" (losing add/reorder/remove) or have the walk wander
// into the SENDING strip's own chain and list its inserts as this bus's.
TEST(MixerModelBusColumnTests, ASendWiredIntoABusIsNeverListedAsAnInsertAndStaysLinear) {
    AudioEngine engine;
    auto& graph = engine.getGraph();
    graph.setPlayConfigDetails(0, 2, 44100.0, 512);
    synth::TimelineDoc doc;
    synth::MacroSet macros;

    const auto track = doc.addTrack(synth::TrackKind::Audio, "Vocals");
    const auto rig = buildLinearChannelRigMMT(graph, doc, track);
    ASSERT_NE(rig.strip, nullptr);

    const synth::DefaultChannelLayout layout{{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}};
    const auto channel = synth::buildBusChannel(graph, layout);
    ASSERT_NE(channel.strip, nullptr);

    ASSERT_EQ(synth::addSend(graph, rig.strip->nodeID, channel.strip->nodeID), 0)
        << "the source strip's send lands on the head of the bus's own chain";
    EXPECT_NE(synth::busChainHead(graph, channel.strip->nodeID), channel.strip->nodeID);
    EXPECT_TRUE(graph.isConnected({{rig.strip->nodeID, ChannelStripModule::sendLeftChannel(0)},
                                   {synth::busChainHead(graph, channel.strip->nodeID), 0}}));

    const auto snapshot = synth::buildMixerSnapshot(graph, doc, macros);
    const auto* busColumn = columnFor(snapshot, channel.strip->nodeID);
    ASSERT_NE(busColumn, nullptr);

    ASSERT_EQ(busColumn->inserts.size(), 3u) << "still just the bus's own Gate/EQ/Compressor";
    EXPECT_EQ(busColumn->inserts[0].name, "Gate");
    EXPECT_EQ(busColumn->inserts[1].name, "Parametric EQ");
    EXPECT_EQ(busColumn->inserts[2].name, "Compressor");
    EXPECT_TRUE(busColumn->insertChainIsLinear) << "a feeding send is a source, not a branch";
    EXPECT_EQ(busColumn->kind, synth::MixerColumn::Kind::Bus) << "a fed Add-bus bus stays a bus";
    ASSERT_EQ(busColumn->busSources.size(), 1u);
    EXPECT_EQ(busColumn->busSources[0], "Vocals");
    EXPECT_TRUE(busColumn->receivesFrom.empty());
}
