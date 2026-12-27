// EqKeySourceTests.cpp (docs/mixer/sends-and-buses.md#an-eq-bands-source): choosing the channel an EQ band listens to,
// on a bare graph. A pick is a Key send on the lowest free key; bands share a source; a key nobody listens to any more
// is unplugged when a pick made it, and never when the user plugged it.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/SidechainConnections.h"
#include "Mixer/EqKeySource/EqKeySource.h"
#include "Mixer/MixerSends/MixerSends.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/ParametricEQModule.h"
#include <cmath>
#include <gtest/gtest.h>

namespace {

using NodeID = juce::AudioProcessorGraph::NodeID;
using synth::EqKeyPick;

/** An EQ feeding its own strip, and `count` other strips to listen to. */
struct EqKeyRig {
    juce::AudioProcessorGraph graph;
    NodeID eqId, bass;
    std::vector<NodeID> sources;
    ParametricEQModule* eq = nullptr;

    explicit EqKeyRig(int count) {
        graph.setPlayConfigDetails(2, 2, 48000.0, 64);
        const auto add = [&](const char* type) {
            return graph.addNode(synth::AIStateMapper::createModule(type))->nodeID;
        };
        eqId = add("Parametric EQ");
        bass = add("Channel Strip");
        for (int i = 0; i < count; ++i)
            sources.push_back(add("Channel Strip"));
        graph.addConnection({{eqId, 0}, {bass, 0}});
        graph.addConnection({{eqId, 1}, {bass, ChannelStripModule::kRightBase}});
        eq = dynamic_cast<ParametricEQModule*>(graph.getNodeForId(eqId)->getProcessor());
        for (int band = 0; band < ParametricEQModule::kMaxBands; ++band)
            eq->setBandEnabled(band, true);
    }
    EqKeyPick pick(int band, NodeID strip) {
        const auto result = synth::pickEqBandSource(graph, nullptr, eqId, band, strip);
        synth::publishSidechainConnections(graph);
        return result;
    }
    void listenToItself(int band) {
        synth::pickEqBandKey(graph, eqId, band, -1);
        synth::publishSidechainConnections(graph);
    }
    std::vector<NodeID> feeders(int key) { return synth::findEqKeyFeeders(graph, eqId, key); }
    int sendsOf(NodeID strip) {
        return dynamic_cast<ChannelStripModule*>(graph.getNodeForId(strip)->getProcessor())->getActiveSendCount();
    }
    int keysInUse() {
        int used = 0;
        for (int key = 0; key < ParametricEQModule::kNumKeys; ++key)
            used += feeders(key).empty() ? 0 : 1;
        return used;
    }
    /** A cable straight from a strip's output, as a drag on the canvas makes it. */
    void plugByHand(NodeID strip, int key) {
        const int left = ParametricEQModule::kFirstKeyChannel + key * 2;
        ASSERT_TRUE(graph.addConnection({{strip, 0}, {eqId, left}}));
        ASSERT_TRUE(graph.addConnection({{strip, ChannelStripModule::kRightBase}, {eqId, left + 1}}));
        synth::publishSidechainConnections(graph);
    }
};

} // namespace

TEST(EqKeySource, APickIsAnOrdinaryKeySendOnTheLowestFreeKey) {
    EqKeyRig rig(2);
    ASSERT_EQ(rig.pick(1, rig.sources[0]), EqKeyPick::picked);
    EXPECT_EQ(rig.eq->getBandKey(1), 0);
    EXPECT_FALSE(rig.eq->isBandSourceMissing(1));
    EXPECT_EQ(synth::resolveSendTarget(rig.graph, rig.sources[0], 0), (synth::SendTarget{rig.eqId, true, 0}));
    for (int leg = 0; leg < 2; ++leg)
        EXPECT_TRUE(rig.graph.isConnected(
            {{rig.sources[0], ChannelStripModule::sendLeftChannel(0) + leg * ChannelStripModule::kMaxSends},
             {rig.eqId, ParametricEQModule::kFirstKeyChannel + leg}}));
    ASSERT_EQ(rig.pick(2, rig.sources[1]), EqKeyPick::picked);
    EXPECT_EQ(rig.eq->getBandKey(2), 1);
    EXPECT_EQ(synth::resolveSendTarget(rig.graph, rig.sources[1], 0), (synth::SendTarget{rig.eqId, true, 1}));
    EXPECT_TRUE(synth::sendTargetName(rig.graph, nullptr, synth::SendTarget{rig.eqId, true, 1}).startsWith("Key 2: "));
}

TEST(EqKeySource, ASecondBandSharesTheKeyItsSourceAlreadyFeedsACableIncluded) {
    EqKeyRig rig(2);
    rig.plugByHand(rig.sources[1], 2);
    ASSERT_EQ(rig.pick(1, rig.sources[1]), EqKeyPick::picked);
    EXPECT_EQ(rig.eq->getBandKey(1), 2) << "the cable is as good as a pick";
    EXPECT_EQ(rig.sendsOf(rig.sources[1]), 0);
    ASSERT_EQ(rig.pick(1, rig.sources[0]), EqKeyPick::picked);
    ASSERT_EQ(rig.pick(2, rig.sources[0]), EqKeyPick::picked);
    EXPECT_EQ(rig.eq->getBandKey(2), rig.eq->getBandKey(1));
    EXPECT_EQ(rig.sendsOf(rig.sources[0]), 1);
    EXPECT_EQ(rig.feeders(2), std::vector<NodeID>{rig.sources[1]}) << "nobody listens, but the user plugged it";
}

TEST(EqKeySource, TenSourcesTriedInARowLeaveOneKeyAndOneSendInUse) {
    EqKeyRig rig(10);
    for (const auto source : rig.sources) {
        ASSERT_EQ(rig.pick(1, source), EqKeyPick::picked);
        EXPECT_EQ(rig.eq->getBandKey(1), 0);
        EXPECT_EQ(rig.keysInUse(), 1);
    }
    int sends = 0;
    for (const auto source : rig.sources)
        sends += rig.sendsOf(source);
    EXPECT_EQ(sends, 1);
}

TEST(EqKeySource, TheLastBandToLeaveUnplugsAPickedKeyAndNeverAUsersCable) {
    EqKeyRig rig(2);
    rig.pick(1, rig.sources[0]);
    rig.pick(2, rig.sources[0]);
    rig.listenToItself(1);
    EXPECT_EQ(rig.keysInUse(), 1) << "band 3 still listens";
    rig.listenToItself(2);
    EXPECT_EQ(rig.keysInUse(), 0);
    EXPECT_EQ(rig.sendsOf(rig.sources[0]), 0);
    EXPECT_TRUE(rig.eq->getPickedKey(0).sourceUuid.isEmpty());

    rig.plugByHand(rig.sources[1], 0);
    rig.pick(1, rig.sources[1]);
    rig.listenToItself(1);
    EXPECT_EQ(rig.keysInUse(), 1);

    // A deleted band has left too.
    rig.pick(3, rig.sources[0]);
    EXPECT_EQ(rig.keysInUse(), 2);
    rig.eq->setBandEnabled(3, false);
    EXPECT_TRUE(synth::releaseUnusedEqKeys(rig.graph, rig.eqId));
    EXPECT_EQ(rig.keysInUse(), 1);
}

TEST(EqKeySource, AUsersOwnCableBesideAPickedOneStays) {
    EqKeyRig rig(2);
    rig.pick(1, rig.sources[0]);
    rig.plugByHand(rig.sources[1], 0);
    EXPECT_EQ(rig.feeders(0).size(), 2u);
    rig.listenToItself(1);
    EXPECT_EQ(rig.feeders(0), std::vector<NodeID>{rig.sources[1]});
}

TEST(EqKeySource, WithAllEightKeysTakenItSaysSoAndReplacesNothing) {
    EqKeyRig rig(9);
    for (int i = 0; i < 8; ++i)
        ASSERT_EQ(rig.pick(i, rig.sources[(size_t)i]), EqKeyPick::picked);
    EXPECT_EQ(rig.keysInUse(), 8);
    EXPECT_EQ(rig.pick(9, rig.sources[8]), EqKeyPick::allKeysInUse);
    EXPECT_EQ(rig.eq->getBandKey(9), -1);
    EXPECT_EQ(rig.sendsOf(rig.sources[8]), 0);
    EXPECT_EQ(rig.pick(9, rig.sources[4]), EqKeyPick::picked) << "a connected source can still be shared";
    EXPECT_EQ(rig.eq->getBandKey(9), 4);
    EXPECT_EQ(rig.pick(0, rig.sources[8]), EqKeyPick::picked) << "band 1's own key frees itself";
    EXPECT_EQ(rig.feeders(0), std::vector<NodeID>{rig.sources[8]});

    int shared = 0, offered = 0;
    for (const auto& source : synth::listEqKeySources(rig.graph, rig.eqId)) {
        ++offered;
        shared += source.key >= 0 ? 1 : 0;
    }
    EXPECT_EQ(offered, 9);
    EXPECT_EQ(shared, 8);
}

TEST(EqKeySource, ALoopAndAFullChannelAreRefusedAndChangeNothing) {
    EqKeyRig rig(6);
    EXPECT_EQ(rig.pick(1, rig.bass), EqKeyPick::notAllowed) << "the EQ's own channel";
    EXPECT_EQ(rig.pick(1, NodeID{999}), EqKeyPick::notAllowed);
    for (const auto& source : synth::listEqKeySources(rig.graph, rig.eqId))
        EXPECT_NE(source.strip, rig.bass);

    const auto full = rig.sources[0];
    for (int i = 0; i < ChannelStripModule::kMaxSends; ++i)
        ASSERT_GE(synth::addSend(rig.graph, full, rig.sources[(size_t)i + 1]), 0);
    ASSERT_EQ(rig.pick(1, rig.sources[5]), EqKeyPick::picked);
    const auto before = rig.graph.getConnections();
    EXPECT_EQ(rig.pick(1, full), EqKeyPick::noFreeSend);
    EXPECT_EQ(rig.graph.getConnections(), before);
    EXPECT_EQ(rig.eq->getBandKey(1), 0);
}

// A band that lost its source keeps its key number; a new cable there would make it listen to a stranger.
TEST(EqKeySource, AKeyABandStillNamesIsNotGivenAway) {
    EqKeyRig rig(2);
    rig.pick(1, rig.sources[0]);
    rig.graph.removeNode(rig.sources[0]);
    synth::publishSidechainConnections(rig.graph);
    EXPECT_TRUE(rig.eq->isBandSourceMissing(1));
    EXPECT_TRUE(rig.eq->getPickedKey(0).sourceName.isNotEmpty()) << "so the lost source can be named";
    ASSERT_EQ(rig.pick(2, rig.sources[1]), EqKeyPick::picked);
    EXPECT_EQ(rig.eq->getBandKey(2), 1);
    EXPECT_TRUE(rig.eq->isBandSourceMissing(1));
    ASSERT_EQ(rig.pick(1, rig.sources[1]), EqKeyPick::picked);
    EXPECT_FALSE(rig.eq->isBandSourceMissing(1));
}

TEST(EqKeySource, TheSendMenuOffersEveryShownKeyAndAnOldOneIsKeyOne) {
    EqKeyRig rig(3);
    rig.plugByHand(rig.sources[0], 0);
    const auto targets = synth::enumerateKeySendTargets(rig.graph, rig.sources[1]);
    EXPECT_EQ(targets, (std::vector<synth::SendTarget>{{rig.eqId, true, 0}, {rig.eqId, true, 1}}));
    ASSERT_EQ(synth::addSend(rig.graph, rig.sources[1], targets[1]), 0);
    ASSERT_TRUE(synth::retargetSend(rig.graph, rig.sources[1], 0, targets[0])) << "from Key 2 to Key 1 is a move";
    EXPECT_EQ(synth::resolveSendTarget(rig.graph, rig.sources[1], 0), targets[0]);
    EXPECT_TRUE(rig.feeders(1).empty());
}

// The kick on the bass EQ's key ducks the bass's low band on every hit and leaves its top alone, through a rendered
// graph: the kick plays on input 1, the bass (a low and a high tone) on input 2.
TEST(EqKeySource, TheKickDucksOnlyTheLowBandOfTheBass) {
    using IO = juce::AudioProcessorGraph::AudioGraphIOProcessor;
    constexpr double rate = 48000.0;
    constexpr int block = 64, cycle = 24000, hit = 4800, window = 2400; // 100 ms of kick in every 500 ms
    struct Level {
        double low = 0.0, high = 0.0;
    };
    const auto render = [&](bool dynamic) {
        EqKeyRig rig(1);
        const auto in = rig.graph.addNode(std::make_unique<IO>(IO::audioInputNode))->nodeID;
        const auto out = rig.graph.addNode(std::make_unique<IO>(IO::audioOutputNode))->nodeID;
        for (int leg : {0, ChannelStripModule::kRightBase}) {
            rig.graph.addConnection({{in, 0}, {rig.sources[0], leg}});
            rig.graph.addConnection({{rig.bass, leg}, {out, leg == 0 ? 0 : 1}});
        }
        for (int leg : {0, 1})
            rig.graph.addConnection({{in, 1}, {rig.eqId, leg}});
        const auto set = [&](const char* id, float value) {
            auto* param = findParameterByID(rig.eq, id);
            ASSERT_NE(param, nullptr) << id;
            param->setValueNotifyingHost(param->convertTo0to1(value));
        };
        rig.eq->setBandType(0, ParametricEQModule::BandType::Peak);
        set("band1Freq", 80.0f);
        set("band1Gain", -12.0f);
        set("band1Thresh", -40.0f);
        set("band1Ratio", 20.0f);
        set("band1Release", 50.0f);
        set("band1Dyn", dynamic ? 1.0f : 0.0f);
        EXPECT_EQ(rig.pick(0, rig.sources[0]), EqKeyPick::picked);
        rig.graph.prepareToPlay(rate, block);
        rig.graph.rebuild();

        // Correlation with each tone over the last 50 ms of the hit and of the gap (whole periods of both tones).
        Level during, between;
        double phaseSums[2][2][2] = {};
        juce::AudioBuffer<float> buffer(2, block);
        juce::MidiBuffer midi;
        const auto tone = [&](double hz, int n) { return 2.0 * juce::MathConstants<double>::pi * hz * n / rate; };
        for (int start = 0; start + block <= cycle * 2; start += block) {
            for (int i = 0; i < block; ++i) {
                const int n = start + i;
                buffer.setSample(0, i, n % cycle < hit ? 0.8f * (float)std::sin(tone(60.0, n)) : 0.0f);
                buffer.setSample(1, i, 0.2f * (float)(std::sin(tone(80.0, n)) + std::sin(tone(4000.0, n))));
            }
            rig.graph.processBlock(buffer, midi);
            for (int i = 0; i < block; ++i) {
                const int n = start + i, at = n % cycle;
                const int part = at >= hit - window && at < hit ? 0 : at >= cycle - window ? 1 : -1;
                if (n < cycle || part < 0)
                    continue;
                for (int t : {0, 1}) {
                    const double angle = tone(t == 0 ? 80.0 : 4000.0, n), x = buffer.getSample(0, i);
                    phaseSums[part][t][0] += x * std::sin(angle);
                    phaseSums[part][t][1] += x * std::cos(angle);
                }
            }
        }
        const auto db = [&](int part, int t) {
            return 20.0 * std::log10(std::hypot(phaseSums[part][t][0], phaseSums[part][t][1]) * 2.0 / window + 1e-9);
        };
        during = {db(0, 0), db(0, 1)};
        between = {db(1, 0), db(1, 1)};
        return std::pair{during, between};
    };

    const auto [hitLevel, restLevel] = render(true);
    EXPECT_GT(restLevel.low - hitLevel.low, 9.0) << "the low end dips under the kick";
    EXPECT_NEAR(restLevel.high, hitLevel.high, 0.2) << "the top is untouched";
    // Off, the same band is a plain -12 dB bell: as deep between the hits as under them.
    const auto [offHit, offRest] = render(false);
    EXPECT_NEAR(offHit.low, offRest.low, 0.1);
    EXPECT_NEAR(restLevel.low - offRest.low, 12.0, 0.5);
}
