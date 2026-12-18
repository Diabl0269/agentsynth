// BusInsertsProcessSendsTests.cpp (docs/mixer/sends-and-buses.md): a send into a bus lands on the head of the bus's
// own insert chain, so the bus's inserts process what is sent to it. A real juce::AudioProcessorGraph renders
//
//   Audio In (tone) -> track strip -- send 0 --> bus [Gate -> EQ -> Compressor -> strip] -> Master -> Audio Out
//
// and the Gate (closed by a 0 dB threshold) must silence the bus once it is switched on. The load-time repair for a
// project saved with the send on the bus strip, and the chain-head helpers, are covered beside it.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "MacroSet.h"
#include "Mixer/ChannelFlows/ChannelFlows.h"
#include "Mixer/MixerModel/MixerModel.h"
#include "Mixer/MixerSends/MixerBusHead.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/MacroInletModule.h"
#include "Modules/MasterModule.h"
#include "Modules/ModuleBase.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <cmath>
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

namespace bus_inserts_process_test {

using NodeID = juce::AudioProcessorGraph::NodeID;
using Connection = juce::AudioProcessorGraph::Connection;
using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
constexpr double kSampleRate = 48000.0;
constexpr int kBlockSize = 64;
constexpr int kBusStripRight = ChannelStripModule::kRightBase;

void setParam(juce::AudioProcessor& processor, const juce::String& id, float value) {
    for (auto* p : processor.getParameters())
        if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p))
            if (ranged->getParameterID() == id) {
                ranged->setValueNotifyingHost(ranged->convertTo0to1(value));
                return;
            }
    FAIL() << "no parameter " << id;
}

struct BusRig {
    juce::AudioProcessorGraph graph;
    NodeID input, output, track, bus, gate, eq, comp;

    BusRig() {
        graph.setPlayConfigDetails(2, 2, kSampleRate, kBlockSize);
        input = graph.addNode(std::make_unique<IOProcessor>(IOProcessor::audioInputNode))->nodeID;
        output = graph.addNode(std::make_unique<IOProcessor>(IOProcessor::audioOutputNode))->nodeID;
        track = graph.addNode(synth::AIStateMapper::createModule("Channel Strip"))->nodeID;
        graph.addConnection({{input, 0}, {track, 0}});
        graph.addConnection({{input, 0}, {track, kBusStripRight}});

        const auto channel = synth::buildBusChannel(graph, {{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}});
        bus = channel.strip->nodeID;
        for (auto* node : graph.getNodes()) {
            const auto uuid = node->properties["uuid"].toString();
            if (uuid == channel.gateUuid)
                gate = node->nodeID;
            else if (uuid == channel.eqUuid)
                eq = node->nodeID;
            else if (uuid == channel.compressorUuid)
                comp = node->nodeID;
        }
        graph.addConnection({{channel.master->nodeID, 0}, {output, 0}});
        graph.addConnection({{channel.master->nodeID, 1}, {output, 1}});
    }

    /** Puts the track's send 0 back on the bus STRIP, the way a project saved before the chain head existed has it. */
    void moveSendOntoStrip() {
        for (const auto& c : graph.getConnections())
            if (c.source.nodeID == track && c.source.channelIndex >= ChannelStripModule::sendLeftChannel(0)) {
                graph.removeConnection(c);
                graph.addConnection({c.source, {bus, c.destination.channelIndex == 0 ? 0 : kBusStripRight}});
            }
    }

    /** The bus output's RMS over one second of tone, after a warm-up. */
    float render() {
        graph.prepareToPlay(kSampleRate, kBlockSize);
        graph.rebuild();
        juce::AudioBuffer<float> buffer(2, kBlockSize);
        juce::MidiBuffer midi;
        double sum = 0.0;
        int count = 0;
        for (int block = 0; block < 750; ++block) {
            for (int i = 0; i < kBlockSize; ++i) {
                const double t = (double)(block * kBlockSize + i) / kSampleRate;
                const float v = 0.25f * (float)std::sin(2.0 * juce::MathConstants<double>::pi * 220.0 * t);
                buffer.setSample(0, i, v);
                buffer.setSample(1, i, v);
            }
            graph.processBlock(buffer, midi);
            if (block >= 375)
                for (int i = 0; i < kBlockSize; ++i, ++count)
                    sum += (double)buffer.getSample(0, i) * buffer.getSample(0, i);
        }
        return (float)std::sqrt(sum / count);
    }

    /** Switches the bus's Gate on with a threshold nothing reaches, so it closes. */
    void closeTheGate() {
        auto* gateModule = dynamic_cast<ModuleBase*>(graph.getNodeForId(gate)->getProcessor());
        gateModule->setBypassed(false);
        setParam(*gateModule, "threshold", 0.0f);
        setParam(*gateModule, "range", -80.0f);
    }

    int cablesInto(NodeID node) {
        int n = 0;
        for (const auto& c : graph.getConnections())
            n += c.destination.nodeID == node && c.source.nodeID == track ? 1 : 0;
        return n;
    }
};

// The tests stay inside the namespace: in a unity build a using-directive makes these helpers ambiguous with
// same-named helpers of the neighbouring send tests.

// Regression test for FRO2859: the send landed on the bus strip, past every insert, so a bus insert never touched
// what was sent to it.
TEST(BusInsertsProcessSendsTest, AClosedGateOnTheBusSilencesWhatIsSentToIt) {
    BusRig rig;
    ASSERT_EQ(synth::addSend(rig.graph, rig.track, rig.bus), 0);
    EXPECT_EQ(rig.cablesInto(rig.gate), 2) << "the send lands on the head of the bus's own chain";
    EXPECT_EQ(rig.cablesInto(rig.bus), 0);

    const float open = rig.render();
    ASSERT_GT(open, 0.02f) << "the send is heard through the bypassed chain";
    rig.closeTheGate();
    EXPECT_LT(rig.render(), open * 0.05f) << "the Gate on the bus processes the send";
}

TEST(BusInsertsProcessSendsTest, ARetargetedSendLandsOnTheNewBusHeadToo) {
    BusRig rig;
    const auto first = rig.bus;
    const auto other = synth::buildBusChannel(rig.graph, {{-100, 0}, {0, 0}, {100, 0}, {200, 0}, {300, 0}});
    ASSERT_EQ(synth::addSend(rig.graph, rig.track, first), 0);
    ASSERT_TRUE(synth::retargetSend(rig.graph, rig.track, 0, other.strip->nodeID));
    EXPECT_EQ(rig.cablesInto(rig.gate), 0) << "the old bus no longer receives it";
    EXPECT_EQ(synth::findSendTarget(rig.graph, rig.track, 0), other.strip->nodeID);
    EXPECT_EQ(synth::resolveSendTarget(rig.graph, rig.track, 0).node, other.strip->nodeID);
}

// Regression test for FRO2859: a project saved with its sends on the bus strip is repaired once on load.
TEST(BusInsertsProcessSendsTest, MigratingAnOldBusMovesTheSendOntoTheHeadAndDoesNothingTwice) {
    BusRig rig;
    ASSERT_EQ(synth::addSend(rig.graph, rig.track, rig.bus), 0);
    rig.moveSendOntoStrip();
    ASSERT_EQ(rig.cablesInto(rig.bus), 2);
    EXPECT_EQ(synth::findSendTarget(rig.graph, rig.track, 0), rig.bus) << "the old shape still resolves";

    const float open = rig.render();
    rig.closeTheGate();
    EXPECT_NEAR(rig.render(), open, open * 0.05f) << "the old shape bypasses the bus's inserts";

    EXPECT_EQ(synth::routeAllBusFeedsThroughChains(rig.graph), 1);
    EXPECT_EQ(rig.cablesInto(rig.gate), 2);
    EXPECT_EQ(rig.cablesInto(rig.bus), 0);
    EXPECT_EQ(synth::findSendTarget(rig.graph, rig.track, 0), rig.bus);
    EXPECT_LT(rig.render(), open * 0.05f) << "after the repair the Gate processes the send";

    const auto before = rig.graph.getConnections();
    EXPECT_EQ(synth::routeAllBusFeedsThroughChains(rig.graph), 0);
    EXPECT_EQ(rig.graph.getConnections().size(), before.size()) << "a second pass changes nothing";
    for (const auto& c : before)
        EXPECT_TRUE(rig.graph.isConnected(c));
}

TEST(BusInsertsProcessSendsTest, TheChainHeadIsTheStripWhenTheChainIsEmptyOrBranches) {
    BusRig rig;
    EXPECT_EQ(synth::busChainHead(rig.graph, rig.bus), rig.gate);
    EXPECT_EQ(synth::busHeadInputChannels(rig.graph, rig.gate, rig.bus).first, 0);

    const auto empty = rig.graph.addNode(synth::AIStateMapper::createModule("Channel Strip"))->nodeID;
    EXPECT_EQ(synth::busChainHead(rig.graph, empty), empty);
    EXPECT_EQ(synth::busHeadInputChannels(rig.graph, empty, empty), (std::pair<int, int>{0, kBusStripRight}));

    // A second module feeding the compressor makes the chain branch: the strip stays the landing place.
    const auto extra = rig.graph.addNode(synth::AIStateMapper::createModule("Delay"))->nodeID;
    rig.graph.addConnection({{extra, 0}, {rig.comp, 0}});
    EXPECT_EQ(synth::busChainHead(rig.graph, rig.bus), rig.bus);
}

TEST(BusInsertsProcessSendsTest, RemovingTheLastInsertLeavesTheSendOnBothStripInputs) {
    BusRig rig;
    ASSERT_EQ(synth::addSend(rig.graph, rig.track, rig.bus), 0);
    for (const auto node : {rig.gate, rig.eq, rig.comp}) {
        ASSERT_TRUE(synth::spliceOutInsert(rig.graph, node, rig.bus));
        rig.graph.removeNode(node);
    }
    EXPECT_EQ(synth::busChainHead(rig.graph, rig.bus), rig.bus);
    EXPECT_TRUE(rig.graph.isConnected({{rig.track, ChannelStripModule::sendLeftChannel(0)}, {rig.bus, 0}}));
    EXPECT_TRUE(
        rig.graph.isConnected({{rig.track, ChannelStripModule::sendRightChannel(0)}, {rig.bus, kBusStripRight}}));
}

TEST(BusInsertsProcessSendsTest, AddingTheFirstInsertToAnEmptyBusTakesOverTheSend) {
    BusRig rig;
    ASSERT_EQ(synth::addSend(rig.graph, rig.track, rig.bus), 0);
    for (const auto node : {rig.gate, rig.eq, rig.comp}) {
        ASSERT_TRUE(synth::spliceOutInsert(rig.graph, node, rig.bus));
        rig.graph.removeNode(node);
    }
    const auto reverb = rig.graph.addNode(synth::AIStateMapper::createModule("Reverb"))->nodeID;
    ASSERT_TRUE(synth::spliceInBusHead(rig.graph, rig.bus, reverb));
    EXPECT_EQ(synth::busChainHead(rig.graph, rig.bus), reverb);
    EXPECT_EQ(rig.cablesInto(rig.bus), 0);
    EXPECT_EQ(rig.cablesInto(reverb), 2);
    EXPECT_TRUE(rig.graph.isConnected({{reverb, 0}, {rig.bus, 0}}));
    EXPECT_EQ(synth::findSendTarget(rig.graph, rig.track, 0), rig.bus);
}

// Regression test for FRO2859: a bus sits in a macro, so a send into it runs strip -> port -> Gate. The port is part
// of the send, never the head of the bus's chain and never a row in its insert list.
TEST(BusInsertsProcessSendsTest, AMacroPortBetweenTheSendAndTheGateIsNeitherTheHeadNorAnInsert) {
    BusRig rig;
    ASSERT_EQ(synth::addSend(rig.graph, rig.track, rig.bus), 0);
    const auto inlet = rig.graph.addNode(std::make_unique<MacroInletModule>())->nodeID;
    const int gateRight =
        dynamic_cast<ModuleBase*>(rig.graph.getNodeForId(rig.gate)->getProcessor())->rightAudioLegChannel();
    rig.graph.removeConnection({{rig.track, ChannelStripModule::sendLeftChannel(0)}, {rig.gate, 0}});
    rig.graph.removeConnection({{rig.track, ChannelStripModule::sendRightChannel(0)}, {rig.gate, gateRight}});
    rig.graph.addConnection({{rig.track, ChannelStripModule::sendLeftChannel(0)}, {inlet, 0}});
    rig.graph.addConnection(
        {{rig.track, ChannelStripModule::sendRightChannel(0)}, {inlet, MacroInletModule::kRightBase}});
    rig.graph.addConnection({{inlet, 0}, {rig.gate, 0}});
    rig.graph.addConnection({{inlet, MacroInletModule::kRightBase}, {rig.gate, gateRight}});

    EXPECT_EQ(synth::busChainHead(rig.graph, rig.bus), rig.gate);
    EXPECT_EQ(synth::findSendTarget(rig.graph, rig.track, 0), rig.bus);

    synth::TimelineDoc doc;
    synth::MacroSet macros;
    const auto snapshot = synth::buildMixerSnapshot(rig.graph, doc, macros);
    for (const auto& column : snapshot.columns)
        if (column.nodeId == rig.bus) {
            EXPECT_EQ(column.inserts.size(), 3u) << "Gate, EQ and Compressor only";
            EXPECT_TRUE(column.insertChainIsLinear);
        }
}

} // namespace bus_inserts_process_test
