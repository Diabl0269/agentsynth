// Where a channel and an edited EQ are listened to in a real graph (docs/architecture/channel-listening.md): after the
// EQ, the fader, the pan and the mute, before the solo gate; the EQ's own output when it plays into no single channel;
// and the render, the delete and the rate change around it.

#include "../../FakeAudioIODevice.h"
#include "../../Modules/Filter/AllocationCounter.h"
#include "../../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/ConnectionIndex.h"
#include "AudioEngine/Listening/ChannelListener.h"
#include "AudioEngine/Listening/ListenHub.h"
#include "AudioEngine/Listening/ListenPointLookup.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/FX/ParametricEQModule.h"

#include <cmath>
#include <gtest/gtest.h>
#include <optional>

namespace {
using Graph = juce::AudioProcessorGraph;
constexpr int kListenBlock = 256;

// A steady sine on two legs.
class SineSource : public ModuleBase {
public:
    explicit SineSource(double frequency)
        : ModuleBase("Sine", 0, 2)
        , hz(frequency) {}
    void prepareToPlay(double rate, int) override { step = juce::MathConstants<double>::twoPi * hz / rate; }
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        for (int i = 0; i < buffer.getNumSamples(); ++i, phase += step)
            for (int ch = 0; ch < 2; ++ch)
                buffer.setSample(ch, i, 0.3f * (float)std::sin(phase));
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }
    ModuleType getModuleType() const override { return ModuleType::Math; }

private:
    double hz, step = 0.0, phase = 0.0;
};

struct ListenRig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::shared_ptr<synth::ListenHub> hub = std::make_shared<synth::ListenHub>(synth::ListenHub::Drive::Manual);
    juce::AudioBuffer<float> audio{2, kListenBlock};
    juce::MidiBuffer midi;

    ListenRig() {
        engine.initialise();
        engine.getGraph().clear();
        engine.prepareForHost(48000.0, kListenBlock, 0, 2);
    }
    ~ListenRig() { engine.shutdown(); }

    template <typename M, typename... Args>
    Graph::NodeID add(Args&&... args) {
        return engine.getGraph().addNode(std::make_unique<M>(std::forward<Args>(args)...))->nodeID;
    }
    template <typename M>
    M& at(Graph::NodeID id) {
        return dynamic_cast<M&>(*engine.getGraph().getNodeForId(id)->getProcessor());
    }
    Graph::NodeID addStrip() { return add<ChannelStripModule>(); }
    void wire(Graph::NodeID from, Graph::NodeID to) {
        EXPECT_TRUE(engine.getGraph().addConnection({{from, 0}, {to, 0}}));
    }
    synth::EditedListenPoint pointOf(Graph::NodeID eq) {
        return synth::findEditedListenPoint(engine.getGraph(), synth::ConnectionIndex(engine.getGraph()), eq);
    }
    void render(int passes) {
        for (int pass = 0; pass < passes; ++pass) {
            for (int i = 0; i < 6; ++i) {
                audio.clear();
                engine.processHostBlock(audio, midi);
            }
            hub->tick(6.0 * kListenBlock / 48000.0);
        }
    }
};

float loudestBand(const synth::ListenedChannel& channel) {
    return *std::max_element(channel.bands.db.begin(), channel.bands.db.end());
}
} // namespace

TEST(ListenPoint, AnEqIsHeardInTheChannelItPlaysInto) {
    ListenRig rig;
    const auto eq = rig.add<ParametricEQModule>();
    const auto after = rig.add<ParametricEQModule>(); // an insert between the EQ and the strip
    const auto strip = rig.addStrip(), bus = rig.addStrip();
    rig.wire(eq, after);
    rig.wire(after, strip);
    rig.wire(strip, bus);
    const auto point = rig.pointOf(eq);
    EXPECT_EQ(point.strip, strip);
    EXPECT_FALSE(point.ownOutput);
    EXPECT_EQ(point.tap, synth::listenTapOf(rig.engine.getGraph(), strip));
}

TEST(ListenPoint, WithNoSingleChannelTheEqsOwnOutputIsHeard) {
    ListenRig rig;
    const auto eq = rig.add<ParametricEQModule>();
    EXPECT_TRUE(rig.pointOf(eq).ownOutput) << "wired to nothing";
    const auto one = rig.addStrip(), two = rig.addStrip();
    rig.wire(eq, one);
    EXPECT_FALSE(rig.pointOf(eq).ownOutput);
    rig.wire(eq, two);
    const auto point = rig.pointOf(eq);
    EXPECT_TRUE(point.ownOutput) << "wired to two channels";
    EXPECT_EQ(point.tap, synth::listenTapOf(rig.engine.getGraph(), eq));
    EXPECT_EQ(rig.pointOf(Graph::NodeID{9999}).tap, nullptr);
}

TEST(ListenPoint, AModulationCableIsNotTheWayToAChannel) {
    ListenRig rig;
    const auto eq = rig.add<ParametricEQModule>(), other = rig.add<ParametricEQModule>();
    const auto strip = rig.addStrip();
    rig.engine.getGraph().addConnection({{eq, 0}, {other, 2}}); // into a CV jack of a module in another channel
    rig.wire(other, strip);
    EXPECT_TRUE(rig.pointOf(eq).ownOutput);
}

// Both tracks are read after their own EQ, so cutting the shared band on either ends the clash.
TEST(ListenPoint, CuttingTheSharedBandEndsTheClash) {
    ListenRig rig;
    Graph::NodeID eqs[2], strips[2];
    for (int i = 0; i < 2; ++i) {
        const auto tone = rig.add<SineSource>(1000.0 + 10.0 * i);
        eqs[i] = rig.add<ParametricEQModule>();
        strips[i] = rig.addStrip();
        rig.wire(tone, eqs[i]);
        rig.wire(eqs[i], strips[i]);
    }
    auto& graph = rig.engine.getGraph();
    synth::ChannelListener listener(rig.hub);
    listener.setChannels({"a", rig.pointOf(eqs[0]).tap}, {{"b", synth::listenTapOf(graph, strips[1])}});
    rig.render(60);
    ASSERT_EQ(listener.latest()->compared[0].clashes.size(), 1u);
    auto& eq = rig.at<ParametricEQModule>(eqs[0]);
    const int cut = eq.addBand(9000.0f, ParametricEQModule::BandType::LowCut);
    ASSERT_GE(cut, 0);
    eq.setBandSlope(cut, 48);
    rig.render(150);
    EXPECT_TRUE(listener.latest()->compared[0].clashes.empty());
}

TEST(ListenPoint, AStripIsHeardAfterItsFaderAndMuteButNotItsSoloGate) {
    ListenRig rig;
    const auto tone = rig.add<SineSource>(1000.0);
    const auto stripId = rig.addStrip();
    rig.wire(tone, stripId);
    auto& strip = rig.at<ChannelStripModule>(stripId);
    synth::ChannelListener listener(rig.hub);
    listener.setChannels({"strip", synth::listenTapOf(rig.engine.getGraph(), stripId)}, {});
    rig.render(20);
    const float open = loudestBand(listener.latest()->edited);
    EXPECT_GT(open, -20.0f);

    const auto silent = rig.addStrip();
    rig.at<ChannelStripModule>(silent).setSoloed(true); // another strip's solo silences this one
    rig.render(20);
    EXPECT_NEAR(loudestBand(listener.latest()->edited), open, 0.5f);

    auto* gain = findParameterByID(&strip, "gain");
    gain->setValueNotifyingHost(gain->convertTo0to1(-12.0f));
    rig.render(20);
    EXPECT_NEAR(loudestBand(listener.latest()->edited), open - 12.0f, 0.5f);
    strip.setMuted(true);
    rig.render(20);
    EXPECT_FALSE(listener.latest()->edited.sounding);
}

TEST(ListenPoint, AnEqsOwnOutputIsHeardBypassedAndNotWhenMuted) {
    ListenRig rig;
    const auto tone = rig.add<SineSource>(1000.0);
    const auto eqId = rig.add<ParametricEQModule>();
    rig.wire(tone, eqId);
    synth::ChannelListener listener(rig.hub);
    listener.setChannels({"eq", rig.pointOf(eqId).tap}, {});
    rig.render(20);
    const float open = loudestBand(listener.latest()->edited);
    EXPECT_GT(open, -20.0f);
    auto& eq = rig.at<ParametricEQModule>(eqId);
    eq.setBypassed(true);
    rig.render(20);
    EXPECT_NEAR(loudestBand(listener.latest()->edited), open, 0.5f);
    eq.setBypassed(false); // a bypassed module passes its dry signal even while muted
    eq.setMuted(true);
    rig.render(20);
    EXPECT_FALSE(listener.latest()->edited.sounding);
}

TEST(ListenPoint, DeletingWhatIsListenedToIsSafeAndReported) {
    ListenRig rig;
    const auto tone = rig.add<SineSource>(1000.0);
    const auto strip = rig.addStrip(), other = rig.addStrip();
    rig.wire(tone, strip);
    rig.wire(tone, other);
    auto& graph = rig.engine.getGraph();
    synth::ChannelListener listener(rig.hub);
    listener.setChannels({"kept", synth::listenTapOf(graph, strip)}, {{"gone", synth::listenTapOf(graph, other)}});
    rig.render(20);
    // The graph frees a removed module a moment later, on the message thread, once a render has let go of it.
    const auto closesSoon = [&](const auto& closed) {
        return synth::test::waitUntil([&] {
            rig.render(1);
            return closed(*listener.latest());
        });
    };
    graph.removeNode(other);
    EXPECT_TRUE(closesSoon([](const synth::ListenFrame& f) { return f.compared[0].closed; }));
    EXPECT_FALSE(listener.latest()->edited.closed);
    EXPECT_EQ(synth::listenTapOf(graph, other), nullptr);
    graph.clear(); // the project goes
    EXPECT_TRUE(closesSoon([](const synth::ListenFrame& f) { return f.edited.closed; }));
}

TEST(ListenPoint, AListenerMayOutliveTheEngine) {
    std::optional<ListenRig> rig;
    rig.emplace();
    const auto strip = rig->addStrip();
    const auto hub = rig->hub;
    synth::ChannelListener listener(hub);
    listener.setChannels({"strip", synth::listenTapOf(rig->engine.getGraph(), strip)}, {});
    rig->render(2);
    rig.reset();
    hub->tick(0.033);
    EXPECT_TRUE(listener.latest()->edited.closed);
}

TEST(ListenPoint, FollowsASampleRateChange) {
    ListenRig rig;
    const auto tone = rig.add<SineSource>(1000.0);
    const auto strip = rig.addStrip();
    rig.wire(tone, strip);
    synth::ChannelListener listener(rig.hub);
    listener.setChannels({"strip", synth::listenTapOf(rig.engine.getGraph(), strip)}, {});
    rig.render(20);
    EXPECT_NEAR(listener.latest()->edited.bands.binHz, 48000.0 / 8192, 1.0e-6);
    rig.engine.prepareForHost(96000.0, kListenBlock, 0, 2);
    rig.render(40);
    const auto& edited = listener.latest()->edited;
    EXPECT_NEAR(edited.bands.binHz, 96000.0 / 16384, 1.0e-6);
    ASSERT_TRUE(edited.sounding);
    const auto loudest = std::max_element(edited.bands.db.begin(), edited.bands.db.end()) - edited.bands.db.begin();
    EXPECT_NEAR(synth::ListenBand::centreHz((int)loudest), 1000.0f, 120.0f);
}

TEST(ListenPoint, ListeningAddsNoAllocationToTheRender) {
    ChannelStripModule strip;
    ParametricEQModule eq;
    std::vector<synth::ListenHandle> handles;
    juce::MidiBuffer midi;
    ModuleBase* const modules[] = {&strip, &eq};
    for (auto* module : modules) {
        module->setRateAndBufferSizeDetails(48000.0, kListenBlock);
        module->prepareToPlay(48000.0, kListenBlock);
        const auto tap = module->listenPoint().tap();
        handles.emplace_back(tap);
        juce::AudioBuffer<float> buffer(
            std::max(module->getTotalNumInputChannels(), module->getTotalNumOutputChannels()), kListenBlock);
        synth::ListenTap::Cursor cursor;
        std::vector<float> left, right;
        double rate = 0.0;
        for (int i = 0; i < 80; ++i) {
            buffer.clear();
            buffer.setSample(0, 0, 0.5f);
            int allocations = 0;
            {
                const synth::test::AllocationScope scope;
                module->processBlock(buffer, midi);
                allocations = scope.count();
            }
            ASSERT_EQ(allocations, 0) << module->getName() << " block " << i;
            tap->read(cursor, left, right, rate);
        }
        EXPECT_EQ(rate, 48000.0) << module->getName() << " was never heard";
    }
}
