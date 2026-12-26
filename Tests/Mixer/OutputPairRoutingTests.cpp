// A mixer channel routed to another output pair plays only there, past Master, through the engine's real device
// callback; a pair the device lacks (or has switched off) falls back to Main; the plugin never routes; the choice is
// saved, loads as Main from an old project, and is one named undo step.
#include "../FakeAudioIODevice.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AppUndoManager.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/DirectOutBus.h"
#include "AudioEngine/SilentAudioDevice.h"
#include "Mixer/OutputPair.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/MasterModule.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>
#include <vector>

using NodeID = juce::AudioProcessorGraph::NodeID;
using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;
using synth::OutputPair;
using synth::test::FakeAudioIODevice;

namespace {

constexpr int kBlock = synth::test::kFakeDeviceBlockSize;
constexpr int kRight = ChannelStripModule::kRightBase;
constexpr float kHeard = 0.01f;
constexpr float kSilent = 1.0e-6f;

class ConstantSource : public juce::AudioProcessor {
public:
    ConstantSource()
        : AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "Constant"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
            juce::FloatVectorOperations::fill(buffer.getWritePointer(ch), 0.25f, buffer.getNumSamples());
    }
    double getTailLengthSeconds() const override { return 0.0; }
    bool acceptsMidi() const override { return false; }
    bool producesMidi() const override { return false; }
    juce::AudioProcessorEditor* createEditor() override { return nullptr; }
    bool hasEditor() const override { return false; }
    int getNumPrograms() override { return 1; }
    int getCurrentProgram() override { return 0; }
    void setCurrentProgram(int) override {}
    const juce::String getProgramName(int) override { return {}; }
    void changeProgramName(int, const juce::String&) override {}
    void getStateInformation(juce::MemoryBlock&) override {}
    void setStateInformation(const void*, int) override {}
};

NodeID addFactoryNode(juce::AudioProcessorGraph& graph, const juce::String& type) {
    auto node = graph.addNode(synth::AIStateMapper::createModule(type));
    return node != nullptr ? node->nodeID : NodeID{};
}

// A source into one strip, the strip into Master, Master into Audio Output 1/2: the app's own mix shape. The graph's
// channel count is set before Audio Output is added (an IO node keeps the count it was added with).
struct Rig {
    AudioEngine engine;
    NodeID strip;
    int outputs;

    explicit Rig(int numOutputs, AudioEngine::HostMode mode = AudioEngine::HostMode::Standalone)
        : engine(mode)
        , outputs(numOutputs) {
        auto& graph = engine.getGraph();
        graph.setPlayConfigDetails(0, numOutputs, synth::test::kFakeDeviceSampleRate, kBlock);
        const auto out = graph.addNode(std::make_unique<IOProcessor>(IOProcessor::audioOutputNode))->nodeID;
        const auto master = addFactoryNode(graph, "Master");
        strip = addFactoryNode(graph, "Channel Strip");
        const auto source = graph.addNode(std::make_unique<ConstantSource>())->nodeID;
        graph.addConnection({{source, 0}, {strip, 0}});
        graph.addConnection({{source, 1}, {strip, kRight}});
        graph.addConnection({{strip, 0}, {master, MasterModule::kMixLeft}});
        graph.addConnection({{strip, kRight}, {master, MasterModule::kMixRight}});
        graph.addConnection({{master, 0}, {out, 0}});
        graph.addConnection({{master, 1}, {out, 1}});
    }

    ChannelStripModule& stripModule() {
        return *dynamic_cast<ChannelStripModule*>(engine.getGraph().getNodeForId(strip)->getProcessor());
    }

    // The peak of each callback channel over the last of `blocks` blocks (past the 10 ms route glide).
    std::vector<float> render(int callbackChannels, int blocks = 3) {
        std::vector<std::vector<float>> data((size_t)callbackChannels, std::vector<float>((size_t)kBlock));
        std::vector<float*> outs;
        for (auto& channel : data)
            outs.push_back(channel.data());
        for (int b = 0; b < blocks; ++b)
            engine.audioDeviceIOCallbackWithContext(nullptr, 0, outs.data(), callbackChannels, kBlock, {});
        std::vector<float> peaks;
        for (const auto& channel : data) {
            float peak = 0.0f;
            for (const float sample : channel)
                peak = std::max(peak, std::abs(sample));
            peaks.push_back(peak);
        }
        return peaks;
    }
};

} // namespace

TEST(OutputPair, LabelsStateTextAndParse) {
    EXPECT_EQ(synth::outputPairLabel({}), "Main 1/2");
    EXPECT_EQ(synth::outputPairLabel({2, 2}), "3/4");
    EXPECT_EQ(synth::outputPairLabel({6, 1}), "7");
    EXPECT_EQ(synth::outputPairStateText({}), "main");
    EXPECT_EQ(synth::parseOutputPair("3/4"), (OutputPair{2, 2}));
    EXPECT_EQ(synth::parseOutputPair("7"), (OutputPair{6, 1}));
    for (const auto* junk : {"", "main", "4/5", "1/2", "0", "x", "9/12", "-3"})
        EXPECT_TRUE(synth::parseOutputPair(junk).isMain()) << junk;
}

TEST(OutputPair, ADeviceListsMainThenItsPairsThenAMonoLeftover) {
    EXPECT_EQ(synth::outputPairsForDevice(2), (std::vector<OutputPair>{{}}));
    EXPECT_EQ(synth::outputPairsForDevice(4), (std::vector<OutputPair>{{}, {2, 2}}));
    EXPECT_EQ(synth::outputPairsForDevice(7), (std::vector<OutputPair>{{}, {2, 2}, {4, 2}, {6, 1}}));
    EXPECT_EQ(synth::outputPairsForDevice(0), (std::vector<OutputPair>{{}}));
    EXPECT_TRUE(synth::deviceHasOutputPair({2, 2}, 4));
    EXPECT_FALSE(synth::deviceHasOutputPair({2, 2}, 3));
}

TEST(OutputPairRouting, ATrackOn34PlaysOnlyOn34AndOnMainOnlyOn12) {
    Rig rig(4);
    FakeAudioIODevice fake(0, 4);
    rig.engine.audioDeviceAboutToStart(&fake);

    auto onMain = rig.render(4);
    EXPECT_GT(onMain[0], kHeard);
    EXPECT_GT(onMain[1], kHeard);
    EXPECT_LT(onMain[2], kSilent);
    EXPECT_LT(onMain[3], kSilent);

    ASSERT_TRUE(rig.engine.setStripOutputPair(rig.strip, {2, 2}));
    EXPECT_TRUE(rig.stripModule().isDiverted());
    auto on34 = rig.render(4);
    EXPECT_LT(on34[0], kSilent) << "a track sent to 3/4 goes straight there, not through Master";
    EXPECT_LT(on34[1], kSilent);
    EXPECT_GT(on34[2], kHeard);
    EXPECT_GT(on34[3], kHeard);
    EXPECT_NEAR(on34[2], onMain[0], 1.0e-4f) << "the same level as on Main (Master at unity)";

    ASSERT_TRUE(rig.engine.setStripOutputPair(rig.strip, {}));
    auto back = rig.render(4);
    EXPECT_GT(back[0], kHeard);
    EXPECT_LT(back[2], kSilent) << "the glide back leaves nothing on 3/4";
    rig.engine.audioDeviceStopped();
}

// The callback gets the open outputs only, in order: with 1, 2, 5 and 6 open, output 5 is its third channel.
TEST(OutputPairRouting, APairReachesItsCallbackChannelWhenOutputsBetweenAreOff) {
    Rig rig(4);
    FakeAudioIODevice fake(0, 4);
    juce::BigInteger active;
    active.setRange(0, 2, true);
    active.setRange(4, 2, true);
    fake.setOutputs(6, active);
    rig.engine.audioDeviceAboutToStart(&fake);

    EXPECT_FALSE(rig.engine.isOutputPairLive({2, 2})) << "3/4 is switched off";
    EXPECT_TRUE(rig.engine.isOutputPairLive({4, 2}));
    ASSERT_TRUE(rig.engine.setStripOutputPair(rig.strip, {4, 2}));
    auto peaks = rig.render(4);
    EXPECT_LT(peaks[0], kSilent);
    EXPECT_LT(peaks[1], kSilent);
    EXPECT_GT(peaks[2], kHeard) << "output 5";
    EXPECT_GT(peaks[3], kHeard) << "output 6";
    rig.engine.audioDeviceStopped();
}

TEST(OutputPairRouting, AMonoOutputGetsBothLegs) {
    Rig rig(4);
    FakeAudioIODevice fake(0, 3);
    rig.engine.audioDeviceAboutToStart(&fake);
    ASSERT_EQ(rig.engine.availableOutputPairs(), (std::vector<OutputPair>{{}, {2, 1}}));
    ASSERT_TRUE(rig.engine.setStripOutputPair(rig.strip, {2, 1}));
    auto peaks = rig.render(3);
    EXPECT_LT(peaks[0], kSilent);
    EXPECT_GT(peaks[2], kHeard);
    rig.engine.audioDeviceStopped();
}

// A device that loses the pair sends the strip back to Main and keeps the choice, so the menu can show it and the
// pair plays again when the device returns.
TEST(OutputPairRouting, APairTheDeviceLostFallsBackToMainAndComesBack) {
    Rig rig(4);
    FakeAudioIODevice four(0, 4);
    rig.engine.audioDeviceAboutToStart(&four);
    ASSERT_TRUE(rig.engine.setStripOutputPair(rig.strip, {2, 2}));
    EXPECT_GT(rig.render(4)[2], kHeard);
    rig.engine.audioDeviceStopped();

    FakeAudioIODevice two(0, 2);
    rig.engine.audioDeviceAboutToStart(&two);
    EXPECT_FALSE(rig.engine.isOutputPairLive({2, 2}));
    EXPECT_FALSE(rig.stripModule().isDiverted());
    EXPECT_EQ(rig.stripModule().getOutputPair(), (OutputPair{2, 2})) << "the choice is kept, not silently lost";
    auto onTwo = rig.render(2);
    EXPECT_GT(onTwo[0], kHeard) << "the strip plays on Main instead of going silent";
    EXPECT_GT(onTwo[1], kHeard);
    rig.engine.audioDeviceStopped();

    rig.engine.audioDeviceAboutToStart(&four);
    EXPECT_TRUE(rig.stripModule().isDiverted());
    auto again = rig.render(4);
    EXPECT_LT(again[0], kSilent);
    EXPECT_GT(again[2], kHeard);
    rig.engine.audioDeviceStopped();
}

TEST(OutputPairRouting, ThePluginNeverRoutesPastMain) {
    Rig rig(2, AudioEngine::HostMode::Hosted);
    rig.engine.prepareForHost(synth::test::kFakeDeviceSampleRate, kBlock, 0, 2);
    EXPECT_FALSE(rig.engine.canRouteOutputPairs());
    EXPECT_EQ(rig.engine.availableOutputPairs(), (std::vector<OutputPair>{{}}));
    rig.engine.setStripOutputPair(rig.strip, {2, 2});
    EXPECT_FALSE(rig.stripModule().isDiverted());
    juce::AudioBuffer<float> buffer(2, kBlock);
    juce::MidiBuffer midi;
    for (int b = 0; b < 3; ++b) {
        buffer.clear();
        rig.engine.processHostBlock(buffer, midi);
    }
    EXPECT_GT(buffer.getMagnitude(0, 0, kBlock), kHeard);
    rig.engine.releaseFromHost();
}

TEST(OutputPairRouting, TheChoiceIsSavedAndAnOldProjectLoadsOnMain) {
    ChannelStripModule strip;
    strip.setOutputPair({2, 2});
    const auto saved = strip.getExtraState();
    EXPECT_EQ(saved.getProperty("output", {}).toString(), "3/4");

    ChannelStripModule reloaded;
    reloaded.setExtraState(juce::JSON::parse(juce::JSON::toString(saved)));
    EXPECT_EQ(reloaded.getOutputPair(), (OutputPair{2, 2}));

    // An old project's strip state has its shape but no "output": it loads on Main.
    auto old = juce::JSON::parse(juce::JSON::toString(saved));
    old.getDynamicObject()->removeProperty("output");
    reloaded.setExtraState(old);
    EXPECT_TRUE(reloaded.getOutputPair().isMain());
}

TEST(OutputPairRouting, UndoPutsThePairBackUnderAReadableName) {
    Rig rig(4);
    FakeAudioIODevice fake(0, 4);
    rig.engine.audioDeviceAboutToStart(&fake);
    AppUndoManager undo;
    auto& strip = rig.stripModule();
    const auto before = strip.getExtraState();
    rig.engine.setStripOutputPair(rig.strip, {2, 2});
    undo.recordNodeExtraStateChange(rig.engine.getGraph(), rig.strip, before, strip.getExtraState(),
                                    "Set Bass output to 3/4");
    // The Undo History row reads the step label, not the generic "Edit module".
    ASSERT_FALSE(undo.getHistory().done.empty());
    EXPECT_EQ(undo.getHistory().done.back().label, "Set Bass output to 3/4");

    ASSERT_TRUE(undo.getUndoManager().undo());
    EXPECT_TRUE(rig.stripModule().getOutputPair().isMain());
    rig.engine.refreshOutputRouting(); // what the engine timer does when it sees the change
    EXPECT_FALSE(rig.stripModule().isDiverted());
    EXPECT_GT(rig.render(4)[0], kHeard);

    ASSERT_TRUE(undo.getUndoManager().redo());
    rig.engine.refreshOutputRouting();
    EXPECT_TRUE(rig.stripModule().isDiverted());
    EXPECT_GT(rig.render(4)[2], kHeard);
    rig.engine.audioDeviceStopped();
}

TEST(OutputPairRouting, ARemovedStripGivesItsSlotBack) {
    Rig rig(4);
    FakeAudioIODevice fake(0, 4);
    rig.engine.audioDeviceAboutToStart(&fake);
    rig.engine.setStripOutputPair(rig.strip, {2, 2});
    const void* owner = &rig.stripModule();
    auto& outs = rig.engine.getDirectOutsForTest();
    EXPECT_NE(outs.slotOf(owner), synth::DirectOutBus::kNoSlot);
    rig.engine.getGraph().removeNode(rig.strip);
    rig.engine.refreshOutputRouting();
    EXPECT_EQ(outs.slotOf(owner), synth::DirectOutBus::kNoSlot);
    EXPECT_EQ(outs.usedSlotsForTest(), 1) << "the slot stays made, for the next strip to reuse";
    rig.engine.audioDeviceStopped();
}

TEST(SilentAudioDeviceOutputs, ItNamesItsOutputsAndOpensOnlyWhatItHas) {
    synth::SilentAudioIODevice two;
    EXPECT_EQ(two.getOutputChannelNames(), (juce::StringArray{"Left", "Right"}));

    synth::SilentAudioIODevice four(0, 4);
    EXPECT_EQ(four.getOutputChannelNames().size(), 4);
    juce::BigInteger asked;
    asked.setRange(0, 8, true);
    four.open({}, asked, 48000.0, 512);
    EXPECT_EQ(four.getActiveOutputChannels().countNumberOfSetBits(), 4) << "asking for more opens what it has";
    four.close();
}
