// The engine's cable probe (docs/architecture/audio-engine.md#cable-probe): it copies the watched cable's own output
// channel, not the module's one scope feed, keeps a module that would sleep rendering, and survives its node going.

#include "../FakeAudioIODevice.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/CableProbe.h"
#include "Modules/MathModule.h"
#include "Modules/OscillatorModule.h"

#include <atomic>
#include <cmath>
#include <gtest/gtest.h>
#include <limits>
#include <thread>
#include <vector>

namespace {

using Graph = juce::AudioProcessorGraph;
constexpr int kBlock = 128;
constexpr double kRate = 48000.0;

// Holds a value of its own on every output channel.
class LevelsModule : public ModuleBase {
public:
    explicit LevelsModule(std::vector<float> v)
        : ModuleBase("Levels", 0, (int)v.size())
        , levels(std::move(v)) {
        enableVisualBuffer(true);
    }
    void prepareToPlay(double, int) override {}
    void processModuleBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch) {
            const float v = ch < (int)levels.size() ? levels[(size_t)ch] : 0.0f;
            for (int i = 0; i < buffer.getNumSamples(); ++i)
                buffer.setSample(ch, i, v);
        }
    }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    ModulationCategory getModulationCategory() const override { return ModulationCategory::Other; }
    ModuleType getModuleType() const override { return ModuleType::Math; }
    std::vector<float> levels;
};

struct Rig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    juce::AudioBuffer<float> audio{2, kBlock};
    juce::MidiBuffer midi;

    Rig() {
        engine.initialise();
        engine.getGraph().clear();
        engine.prepareForHost(kRate, kBlock, 0, 2);
    }
    ~Rig() { engine.shutdown(); }
    template <typename M, typename... Args>
    Graph::Node::Ptr add(Args&&... args) {
        return engine.getGraph().addNode(std::make_unique<M>(std::forward<Args>(args)...));
    }
    void render(int blocks) {
        for (int i = 0; i < blocks; ++i) {
            audio.clear();
            engine.processHostBlock(audio, midi);
        }
    }
    std::vector<float> ring() {
        std::vector<float> out((size_t)engine.getCableProbe().ring().getSize());
        engine.getCableProbe().ring().copyTo(out);
        return out;
    }
};

synth::CableTap tapOf(const Graph::Node::Ptr& node, int channel) { return {node->nodeID.uid, channel}; }

} // namespace

TEST(CableProbe, CopiesTheWatchedChannelAndNoOther) {
    Rig rig;
    const auto node = rig.add<LevelsModule>(std::vector<float>{0.1f, -0.4f, 0.7f});
    for (const int channel : {1, 2, 0}) {
        ASSERT_TRUE(rig.engine.watchCable(tapOf(node, channel)));
        rig.render(1024 / kBlock);
        const float expected = dynamic_cast<LevelsModule*>(node->getProcessor())->levels[(size_t)channel];
        for (const float x : rig.ring())
            ASSERT_FLOAT_EQ(x, expected) << "channel " << channel;
    }
}

TEST(CableProbe, AnotherCableStartsFromAnEmptyRing) {
    Rig rig;
    const auto node = rig.add<LevelsModule>(std::vector<float>{0.5f, 0.25f});
    rig.engine.watchCable(tapOf(node, 0));
    rig.render(20);
    rig.engine.watchCable(tapOf(node, 1));
    EXPECT_EQ(rig.engine.getCableProbe().ring().peakMagnitude(), 0.0f);
    rig.render(1);
    EXPECT_FLOAT_EQ(rig.engine.getCableProbe().ring().peakMagnitude(), 0.25f);
}

TEST(CableProbe, WatchingTheSameCableAgainKeepsItsPicture) {
    Rig rig;
    const auto node = rig.add<LevelsModule>(std::vector<float>{0.5f});
    rig.engine.watchCable(tapOf(node, 0));
    rig.render(20);
    rig.engine.watchCable(tapOf(node, 0));
    EXPECT_FLOAT_EQ(rig.ring().front(), 0.5f);
}

TEST(CableProbe, AnAttenuverterIsReadAfterItsAmount) {
    Rig rig;
    const auto source = rig.add<LevelsModule>(std::vector<float>{0.8f});
    const auto atten = rig.engine.getGraph().addNode(synth::AIStateMapper::createModule("Attenuverter"));
    const auto sink = rig.add<MathModule>();
    rig.engine.getGraph().addConnection({{source->nodeID, 0}, {atten->nodeID, 0}});
    rig.engine.getGraph().addConnection({{atten->nodeID, 0}, {sink->nodeID, 0}});
    auto* amount = findParameterByID(atten->getProcessor(), "amount");
    amount->setValueNotifyingHost(amount->convertTo0to1(-0.5f));
    ASSERT_TRUE(rig.engine.watchCable(tapOf(atten, 0)));
    rig.render(60);
    EXPECT_NEAR(rig.ring().back(), -0.4f, 1.0e-3f);
}

TEST(CableProbe, UnwatchedNothingIsCopied) {
    Rig rig;
    const auto node = rig.add<LevelsModule>(std::vector<float>{0.5f});
    rig.engine.watchCable(tapOf(node, 0));
    rig.engine.unwatchCable();
    rig.render(4);
    EXPECT_EQ(rig.engine.getCableProbe().ring().peakMagnitude(), 0.0f);
}

// The picture falls away with the sound, whichever way the module stops making it.
TEST(CableProbe, AMutedOrBypassedSourceDrawsSilence) {
    for (const char* off : {"muted", "bypassed"}) {
        Rig rig;
        const auto osc = rig.add<OscillatorModule>();
        findParameterByID(osc->getProcessor(), "rateMode")->setValueNotifyingHost(1.0f); // Fixed: sounds with no note
        ASSERT_TRUE(rig.engine.watchCable(tapOf(osc, 0)));
        rig.render(60);
        ASSERT_GT(rig.engine.getCableProbe().ring().peakMagnitude(), 0.1f);
        findParameterByID(osc->getProcessor(), off)->setValueNotifyingHost(1.0f);
        rig.render(200);
        EXPECT_LT(rig.engine.getCableProbe().ring().peakMagnitude(), 1.0e-4f) << off;
    }
}

// A sound panned hard right on one joined cable, or a note that landed on voice 3 of a poly bus.
TEST(CableProbe, ACableOfSeveralChannelsMovesToTheOneThatSounds) {
    Rig rig;
    const auto node = rig.add<LevelsModule>(std::vector<float>{0.0f, 0.2f, 0.6f, 0.4f});
    auto* levels = dynamic_cast<LevelsModule*>(node->getProcessor());
    ASSERT_TRUE(rig.engine.watchCable({node->nodeID.uid, 0, 4, 1}));
    rig.render(60);
    EXPECT_EQ(rig.engine.getCableProbe().shownChannelForTest(), 2) << "the loudest";
    EXPECT_FLOAT_EQ(rig.ring().back(), 0.6f);

    levels->levels = {0.9f, 0.9f, 0.1f, 0.9f};
    rig.render(60);
    EXPECT_FLOAT_EQ(rig.ring().back(), 0.1f) << "it stays on one signal while that one sounds";

    ASSERT_TRUE(rig.engine.watchCable({node->nodeID.uid, 1, 2, 2}));
    levels->levels = {0.9f, 0.0f, 0.9f, 0.3f};
    rig.render(60);
    EXPECT_FLOAT_EQ(rig.ring().back(), 0.3f) << "a stride skips the channels between the legs";
}

TEST(CableProbe, ASlowTapHoldsTwoSecondsAndKeepsAShortTrigger) {
    Rig rig;
    const auto node = rig.add<LevelsModule>(std::vector<float>{0.0f});
    auto* levels = dynamic_cast<LevelsModule*>(node->getProcessor());
    ASSERT_TRUE(rig.engine.watchCable({node->nodeID.uid, 0, 1, 1, true}));
    levels->levels = {1.0f};
    rig.render(1);
    levels->levels = {0.0f};
    rig.render((int)(1.8 * kRate) / kBlock);
    EXPECT_FLOAT_EQ(rig.engine.getCableProbe().ring().peakMagnitude(), 1.0f) << "still in the picture after 1.8 s";
    rig.render((int)(0.4 * kRate) / kBlock);
    EXPECT_EQ(rig.engine.getCableProbe().ring().peakMagnitude(), 0.0f);
}

TEST(CableProbe, ANonFiniteSampleIsDrawnAsSilence) {
    Rig rig;
    const auto node = rig.add<LevelsModule>(std::vector<float>{std::numeric_limits<float>::quiet_NaN()});
    rig.engine.watchCable(tapOf(node, 0));
    rig.render(4);
    for (const float x : rig.ring())
        ASSERT_EQ(x, 0.0f);
}

TEST(CableProbe, ADeletedNodeIsLetGoAndItsReplacementIsPickedUp) {
    Rig rig;
    auto node = rig.add<LevelsModule>(std::vector<float>{0.5f});
    const auto id = node->nodeID;
    ASSERT_TRUE(rig.engine.watchCable({id.uid, 0}));
    node = nullptr;
    rig.engine.getGraph().removeNode(id);
    rig.render(2);
    EXPECT_FALSE(rig.engine.watchCable({id.uid, 0}));
    rig.render(2);

    rig.engine.getGraph().addNode(std::make_unique<LevelsModule>(std::vector<float>{0.3f}), id); // what an undo does
    ASSERT_TRUE(rig.engine.watchCable({id.uid, 0}));
    rig.render(20);
    EXPECT_FLOAT_EQ(rig.ring().back(), 0.3f);
}

TEST(CableProbe, ItKeepsTheWatchedModuleAwake) {
    Rig rig;
    const auto osc = rig.add<OscillatorModule>();
    auto* own = dynamic_cast<ModuleBase*>(osc->getProcessor())->getVisualBuffer();
    ASSERT_NE(own, nullptr);
    EXPECT_FALSE(own->watchedRecently());
    rig.engine.watchCable(tapOf(osc, 0));
    EXPECT_TRUE(own->watchedRecently()) << "what OscillatorModule asks before it sleeps";
}

// The message thread switches cables while the device callback renders on the track workers: each ring only ever holds
// the signal of the cable it was aimed at.
TEST(CableProbe, SwitchingCablesUnderALiveRenderNeverMixesTwoSignals) {
    AudioEngine engine;
    engine.initialise();
    engine.suspendDeviceCallback();
    auto& graph = engine.getGraph();
    graph.clear();
    const auto a = graph.addNode(std::make_unique<LevelsModule>(std::vector<float>{0.25f}));
    const auto b = graph.addNode(std::make_unique<LevelsModule>(std::vector<float>{0.75f}));
    engine.setTrackWorkerCount(2);
    synth::test::FakeAudioIODevice fake(2, 2, 0, 0);
    engine.audioDeviceAboutToStart(&fake);

    std::atomic<bool> stop{false};
    std::thread audio([&] {
        std::vector<float> in(synth::test::kFakeDeviceBlockSize), l(in), r(in);
        const float* inputs[] = {in.data(), in.data()};
        float* outputs[] = {l.data(), r.data()};
        while (!stop.load())
            engine.audioDeviceIOCallbackWithContext(inputs, 2, outputs, 2, synth::test::kFakeDeviceBlockSize, {});
    });
    std::vector<float> ring((size_t)engine.getCableProbe().ring().getSize());
    int mixed = 0, seen = 0;
    for (int i = 0; i < 400; ++i) {
        const bool first = i % 2 == 0;
        engine.watchCable({(first ? a : b)->nodeID.uid, 0});
        const float expected = first ? 0.25f : 0.75f;
        // A yield alone gives the render thread no guaranteed turn (Windows), so wait for its first block.
        const auto deadline = juce::Time::getMillisecondCounter() + 1000u;
        bool rendered = false;
        do {
            juce::Thread::yield();
            engine.getCableProbe().ring().copyTo(ring);
            for (const float x : ring) {
                mixed += x != 0.0f && x != expected ? 1 : 0;
                rendered = rendered || x == expected;
            }
        } while (!rendered && juce::Time::getMillisecondCounter() < deadline);
        seen += rendered ? 1 : 0;
        if (!rendered)
            break; // fails below instead of waiting out every switch
    }
    stop = true;
    audio.join();
    engine.audioDeviceStopped();
    engine.shutdown();
    EXPECT_EQ(mixed, 0);
    EXPECT_EQ(seen, 400) << "a watched cable got no block, so the switches proved nothing";
}
