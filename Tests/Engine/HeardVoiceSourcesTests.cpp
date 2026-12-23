// The status bar's voice count only counts voices that have an audio path to Audio Output.
#include "../TestWait.h"
#include "AudioEngine/AudioEngine.h"
#include "AudioEngine/HeardVoiceSources.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/DrumKit/DrumKitModule.h"
#include "Modules/FX/CompressorModule.h"
#include "Modules/FX/DelayModule.h"
#include "Modules/FilterModule.h"
#include "Modules/MacroOutletModule.h"
#include "Modules/Mallet/MalletModule.h"
#include "Modules/MasterModule.h"
#include "Modules/OscillatorModule.h"
#include "Modules/Pluck/PluckModule.h"
#include "Modules/PolyMidiModule.h"
#include "Modules/SamplerModule.h"
#include "Modules/VCAModule.h"
#include "Modules/WavetableOscillatorModule/WavetableOscillatorModule.h"
#include <gtest/gtest.h>

namespace {

using Graph = juce::AudioProcessorGraph;
using NodeID = Graph::NodeID;

struct Rig {
    AudioEngine engine;
    Graph& graph;
    NodeID out;

    Rig()
        : graph(engine.getGraph()) {
        graph.setPlayConfigDetails(0, 2, 44100.0, 512); // else the output node has no channels to cable into
        out =
            graph
                .addNode(std::make_unique<Graph::AudioGraphIOProcessor>(Graph::AudioGraphIOProcessor::audioOutputNode))
                ->nodeID;
    }
    template <class T, class... Args>
    NodeID add(Args&&... args) {
        return graph.addNode(std::make_unique<T>(std::forward<Args>(args)...))->nodeID;
    }
    void cable(NodeID from, NodeID to, int toChannel = 0, int fromChannel = 0) {
        ASSERT_TRUE(graph.addConnection({{from, fromChannel}, {to, toChannel}}));
    }
    bool heard(NodeID node) { return synth::findHeardVoiceNodes(graph).count(node.uid) != 0; }
    /** A Pluck holding one note, so the count says whether it is counted. */
    NodeID pluck() {
        const auto id = add<PluckModule>();
        auto* processor = graph.getNodeForId(id)->getProcessor();
        processor->prepareToPlay(44100.0, 512);
        juce::AudioBuffer<float> buffer(processor->getTotalNumOutputChannels(), 512);
        juce::MidiBuffer midi;
        midi.addEvent(juce::MidiMessage::noteOn(1, 57, (juce::uint8)100), 0);
        processor->processBlock(buffer, midi);
        return id;
    }
    int count() { return engine.getDisplayVoiceCount(); }
};

} // namespace

TEST(HeardVoiceSources, AnUnconnectedSourceAddsNoVoiceAndAConnectedOneDoes) {
    Rig rig;
    const auto pluck = rig.pluck();
    EXPECT_EQ(rig.count(), 0);
    rig.cable(pluck, rig.out);
    rig.engine.changeListenerCallback(&rig.graph);
    EXPECT_EQ(rig.count(), 1);
}

// The real path: the graph's own change broadcast, delivered by the message loop, redoes the walk.
TEST(HeardVoiceSources, UnpluggingAndReplugingFollowsTheGraphBroadcast) {
    Rig rig;
    const auto pluck = rig.pluck();
    rig.cable(pluck, rig.out);
    synth::test::waitUntil([&] { return rig.count() == 1; });
    ASSERT_EQ(rig.count(), 1);
    ASSERT_TRUE(rig.graph.removeConnection({{pluck, 0}, {rig.out, 0}}));
    synth::test::waitUntil([&] { return rig.count() == 0; });
    EXPECT_EQ(rig.count(), 0);
    rig.cable(pluck, rig.out);
    synth::test::waitUntil([&] { return rig.count() == 1; });
    EXPECT_EQ(rig.count(), 1);
}

// Every kind of counted module: a new one belongs in this list.
TEST(HeardVoiceSources, EverySourceKindIsHeardOnlyWithACableToTheOutput) {
    Rig rig;
    const NodeID sources[] = {rig.add<OscillatorModule>(), rig.add<PluckModule>(),
                              rig.add<MalletModule>(),     rig.add<DrumKitModule>(),
                              rig.add<SamplerModule>(),    rig.add<WavetableOscillatorModule>()};
    for (const auto source : sources) {
        EXPECT_FALSE(rig.heard(source));
        rig.cable(source, rig.out);
        EXPECT_TRUE(rig.heard(source));
    }
}

TEST(HeardVoiceSources, AChainThroughEffectsCountsOnlyWhileItReachesTheOutput) {
    Rig rig;
    const auto pluck = rig.pluck();
    const auto delay = rig.add<DelayModule>();
    rig.cable(pluck, delay);
    EXPECT_FALSE(rig.heard(pluck));
    rig.cable(delay, rig.out);
    EXPECT_TRUE(rig.heard(pluck));
    // Bypass keeps passing sound, so only cables decide.
    dynamic_cast<ModuleBase*>(rig.graph.getNodeForId(delay)->getProcessor())->setBypassed(true);
    EXPECT_TRUE(rig.heard(pluck));
}

TEST(HeardVoiceSources, CvSidechainAndMidiCablesAreNotAnAudioPath) {
    Rig rig;
    const auto filter = rig.add<FilterModule>();
    const auto compressor = rig.add<CompressorModule>();
    rig.cable(filter, rig.out);
    rig.cable(compressor, rig.out, 0);

    const auto modulator = rig.pluck();
    auto* module = dynamic_cast<ModuleBase*>(rig.graph.getNodeForId(filter)->getProcessor());
    rig.cable(modulator, filter, module->getModulationTargets().front().channelIndex);
    EXPECT_FALSE(rig.heard(modulator)) << "a CV cable";

    const auto key = rig.pluck();
    auto* comp = dynamic_cast<ModuleBase*>(rig.graph.getNodeForId(compressor)->getProcessor());
    int keyChannel = 0;
    while (comp->mapInputChannel(keyChannel).role != PortRole::Sidechain)
        ++keyChannel;
    rig.cable(key, compressor, keyChannel);
    EXPECT_FALSE(rig.heard(key)) << "a sidechain key";

    const auto poly = rig.add<PolyMidiModule>();
    const auto osc = rig.add<OscillatorModule>();
    const auto midiIn = rig.add<Graph::AudioGraphIOProcessor>(Graph::AudioGraphIOProcessor::midiInputNode);
    const auto played = rig.add<OscillatorModule>();
    rig.cable(played, rig.out);
    ASSERT_TRUE(rig.graph.addConnection({{midiIn, Graph::midiChannelIndex}, {played, Graph::midiChannelIndex}}));
    EXPECT_FALSE(rig.heard(midiIn)) << "a MIDI cable into a heard module";
    rig.cable(poly, osc, 0); // Pitch
    EXPECT_FALSE(rig.heard(poly)) << "pitch into an unconnected oscillator";
    rig.cable(osc, rig.out);
    EXPECT_TRUE(rig.heard(poly));
    EXPECT_TRUE(rig.heard(osc));
}

TEST(HeardVoiceSources, PolyMidiGatingAnEnvelopeIntoAHeardVcaCounts) {
    Rig rig;
    const auto poly = rig.add<PolyMidiModule>();
    const auto vca = rig.add<VCAModule>();
    const auto filter = rig.add<FilterModule>(); // stands in for any control module between them
    rig.cable(poly, filter, 1, 8);
    rig.cable(filter, vca, 1);
    EXPECT_FALSE(rig.heard(poly));
    rig.cable(vca, rig.out);
    EXPECT_TRUE(rig.heard(poly));
}

TEST(HeardVoiceSources, AMacroPortPassesTheAudioPathEvenWhenItAlsoFeedsACvInput) {
    Rig rig;
    const auto pluck = rig.pluck();
    const auto port = rig.add<MacroOutletModule>();
    const auto filter = rig.add<FilterModule>();
    rig.cable(pluck, port);
    EXPECT_FALSE(rig.heard(pluck)) << "a macro port with nothing on its far side";
    auto* module = dynamic_cast<ModuleBase*>(rig.graph.getNodeForId(filter)->getProcessor());
    rig.cable(port, filter, module->getModulationTargets().front().channelIndex);
    EXPECT_FALSE(rig.heard(pluck));
    rig.cable(port, rig.out);
    EXPECT_TRUE(rig.heard(pluck));
}

TEST(HeardVoiceSources, AStripsMainAndSendCablesBothReachThroughTheMaster) {
    Rig rig;
    const auto direct = rig.pluck();
    const auto sent = rig.pluck();
    const auto strip = rig.add<ChannelStripModule>();
    const auto sender = rig.add<ChannelStripModule>();
    const auto bus = rig.add<ChannelStripModule>();
    const auto master = rig.add<MasterModule>();
    rig.cable(direct, strip);
    rig.cable(strip, master);
    rig.cable(sent, sender);
    rig.cable(sender, bus, 0, ChannelStripModule::sendLeftChannel(0));
    rig.cable(bus, master);
    EXPECT_FALSE(rig.heard(direct)) << "the Master is not cabled yet";
    rig.cable(master, rig.out);
    EXPECT_TRUE(rig.heard(direct));
    EXPECT_TRUE(rig.heard(sent)) << "heard through the send into the bus";
}
