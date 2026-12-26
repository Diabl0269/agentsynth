// What someone listens to while they work never reaches a file: a soloed EQ band, what a dynamic band listens to and
// a suggestion being tried out are dropped from the first sample of a bounce, a stem export and a host's offline
// render, and sound again afterwards. Regression test for FRO3244: a soloed band used to be printed into the bounce.

#include "../../Mixer/MasterSafetyOff.h"
#include "../../UniqueTempDir.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ChannelStripModule.h"
#include "Modules/MasterModule.h"
#include "ParametricEQTestHelpers.h"
#include "Plugin/PluginProcessor.h"
#include "Transport/BounceExporter.h"
#include "Transport/OfflineTransportDriver.h"
#include "Transport/StemExporter.h"
#include <memory>

using namespace eqtest;
using NodeID = juce::AudioProcessorGraph::NodeID;

namespace {

const int kOwner = 0;
const std::vector<synth::eq::EqSuggestedBand> kTried = {{BandType::Peak, 1000.0f, 6.0f, 1.0f}};

/** Noise that is a function of the song position alone, so two renders of the same range are the same. */
class SongNoise : public juce::AudioProcessor {
public:
    SongNoise()
        : AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true)) {}
    const juce::String getName() const override { return "Song Noise"; }
    void prepareToPlay(double, int) override {}
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        juce::int64 at = 0;
        if (auto* head = getPlayHead())
            if (const auto position = head->getPosition())
                at = position->getTimeInSamples().orFallback(0);
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            auto x = (std::uint32_t)(at + i) * 2654435761u;
            x = (x ^ (x >> 15)) * 2246822519u;
            x ^= x >> 13;
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample(ch, i, 0.2f * ((float)x / 4294967296.0f - 0.5f));
        }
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

NodeID addModule(juce::AudioProcessorGraph& graph, const juce::String& type) {
    auto node = graph.addNode(synth::AIStateMapper::createModule(type));
    return node != nullptr ? node->nodeID : NodeID{};
}

/** Noise into an EQ with two bands into a channel strip and the Master. */
ParametricEQModule* buildSong(juce::AudioProcessorGraph& graph) {
    graph.clear();
    const auto noise = graph.addNode(std::make_unique<SongNoise>())->nodeID;
    const auto eqNode = addModule(graph, "Parametric EQ"), strip = addModule(graph, "Channel Strip");
    const auto master = addModule(graph, "Master"), out = addModule(graph, "Audio Output");
    auto* eq = dynamic_cast<ParametricEQModule*>(graph.getNodeForId(eqNode)->getProcessor());
    if (eq == nullptr)
        return nullptr;
    enableBand(*eq, 1, 300.0f, 6.0f, 2.0f);
    enableBand(*eq, 2, 5000.0f, -6.0f, 2.0f);
    bool wired = true;
    for (int ch = 0; ch < 2; ++ch)
        wired = graph.addConnection({{noise, ch}, {eqNode, ch}}) && wired;
    wired = graph.addConnection({{eqNode, 0}, {strip, 0}}) && wired;
    wired = graph.addConnection({{eqNode, 1}, {strip, ChannelStripModule::kRightBase}}) && wired;
    wired = graph.addConnection({{strip, 0}, {master, MasterModule::kMixLeft}}) && wired;
    wired = graph.addConnection({{strip, ChannelStripModule::kRightBase}, {master, MasterModule::kMixRight}}) && wired;
    for (int ch = 0; ch < 2; ++ch)
        wired = graph.addConnection({{master, ch}, {out, ch}}) && wired;
    testutil::turnOffMasterSafetyLimiter(graph);
    return wired ? eq : nullptr;
}

enum class Listening { Nothing, ASoloedBand, ASuggestion, WhatABandListensTo };

void start(ParametricEQModule& eq, Listening what) {
    if (what == Listening::ASoloedBand)
        eq.setSoloBand(1);
    if (what == Listening::ASuggestion)
        eq.setPreview(&kOwner, kTried, 1.0f);
    if (what == Listening::WhatABandListensTo)
        eq.setKeyListenBand(1);
}

/** The app: an engine that already plays live, so a solo or a preview is fully up when the export starts. */
struct App {
    // On the heap: two of these in one test come close to the 1 MB stack of a Windows thread.
    const std::unique_ptr<AudioEngine> engineOwner = std::make_unique<AudioEngine>(AudioEngine::HostMode::Hosted);
    AudioEngine& engine = *engineOwner;
    std::unique_ptr<synth::OfflineTransportDriver> live;
    ParametricEQModule* eq = nullptr;

    explicit App(Listening what) {
        engine.initialise();
        eq = buildSong(engine.getGraph());
        live = std::make_unique<synth::OfflineTransportDriver>(engine, kSampleRate, kBlockSize, 2);
        if (eq == nullptr)
            return;
        start(*eq, what);
        play();
    }
    ~App() {
        engine.releaseFromHost();
        engine.shutdown();
    }
    std::vector<float> play() {
        std::vector<float> out;
        juce::AudioBuffer<float> buffer(2, kBlockSize);
        juce::MidiBuffer midi;
        for (int block = 0; block < 12; ++block) {
            buffer.clear();
            engine.processHostBlock(buffer, midi);
            out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kBlockSize);
        }
        return out;
    }
};

synth::BounceOptions twoBeats() {
    synth::BounceOptions options;
    options.endBeat = 2.0;
    options.sampleRate = kSampleRate;
    options.blockSize = kBlockSize;
    options.bitDepth = 32;
    return options;
}

std::vector<float> samplesOf(const juce::File& file) {
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::AudioFormatReader> reader(wav.createReaderFor(file.createInputStream().release(), true));
    if (reader == nullptr)
        return {};
    juce::AudioBuffer<float> audio((int)reader->numChannels, (int)reader->lengthInSamples);
    reader->read(&audio, 0, audio.getNumSamples(), 0, true, true);
    std::vector<float> out;
    for (int ch = 0; ch < audio.getNumChannels(); ++ch)
        out.insert(out.end(), audio.getReadPointer(ch), audio.getReadPointer(ch) + audio.getNumSamples());
    return out;
}

float loudest(const std::vector<float>& samples) {
    float peak = 0.0f;
    for (const float x : samples)
        peak = std::max(peak, std::abs(x));
    return peak;
}

std::vector<float> bounced(Listening what, bool* soundsAfterwards = nullptr) {
    App app(what);
    if (app.eq == nullptr)
        return {};
    const juce::File file = synth::test::uniqueTempFile("agentsynth_audition_bounce.wav");
    const auto result = synth::BounceExporter::bounce(app.engine, file, twoBeats());
    EXPECT_TRUE(result.ok) << result.message;
    auto out = samplesOf(file);
    file.deleteFile();
    if (soundsAfterwards != nullptr) {
        EXPECT_FALSE(app.engine.getTransport().areAuditionsSuspended());
        App plain(Listening::Nothing);
        const auto options = twoBeats();
        const juce::File other = synth::test::uniqueTempFile("agentsynth_audition_bounce_b.wav");
        EXPECT_TRUE(synth::BounceExporter::bounce(plain.engine, other, options).ok);
        other.deleteFile();
        const auto a = app.play(), b = plain.play();
        *soundsAfterwards = a != b;
    }
    return out;
}

std::vector<float> stemOf(Listening what) {
    App app(what);
    if (app.eq == nullptr)
        return {};
    const juce::File folder = synth::test::uniqueTempFile("agentsynth_audition_stems");
    folder.createDirectory();
    const auto result = synth::StemExporter::exportStems(app.engine, folder, twoBeats());
    EXPECT_TRUE(result.ok) << result.message;
    auto out = result.stemFiles.isEmpty() ? std::vector<float>{} : samplesOf(result.stemFiles[0]);
    folder.deleteRecursively();
    return out;
}

/** The plugin in a host: 12 blocks live, then `offline` or not, and 12 more, which are returned. */
std::vector<float> hosted(Listening what, bool offline) {
    synth::AgentSynthAudioProcessor plugin;
    auto* eq = buildSong(plugin.getAudioEngine().getGraph());
    if (eq == nullptr)
        return {};
    plugin.setPlayConfigDetails(0, 2, kSampleRate, kBlockSize);
    plugin.prepareToPlay(kSampleRate, kBlockSize);
    start(*eq, what);
    juce::AudioBuffer<float> buffer(2, kBlockSize);
    juce::MidiBuffer midi;
    std::vector<float> out;
    for (int block = 0; block < 24; ++block) {
        if (block == 12)
            plugin.setNonRealtime(offline);
        buffer.clear();
        plugin.processBlock(buffer, midi);
        if (block >= 12)
            out.insert(out.end(), buffer.getReadPointer(0), buffer.getReadPointer(0) + kBlockSize);
    }
    plugin.releaseResources();
    return out;
}

} // namespace

TEST(ParametricEQAuditionExport, ABounceIsTheSameWithASoloOrASuggestionSounding) {
    const auto plain = bounced(Listening::Nothing);
    ASSERT_GT(loudest(plain), 0.01f);
    for (const auto what : {Listening::ASoloedBand, Listening::ASuggestion, Listening::WhatABandListensTo}) {
        bool soundsAfterwards = false;
        EXPECT_EQ(bounced(what, &soundsAfterwards), plain) << "from the first sample";
        EXPECT_TRUE(soundsAfterwards) << "back once the file is written";
    }
}

TEST(ParametricEQAuditionExport, AStemIsTheSameWithASoloOrASuggestionSounding) {
    const auto plain = stemOf(Listening::Nothing);
    ASSERT_GT(loudest(plain), 0.01f);
    for (const auto what : {Listening::ASoloedBand, Listening::ASuggestion, Listening::WhatABandListensTo})
        EXPECT_EQ(stemOf(what), plain);
}

TEST(ParametricEQAuditionExport, AHostsOfflineRenderDropsThemFromItsFirstSample) {
    const auto plain = hosted(Listening::Nothing, true);
    ASSERT_GT(loudest(plain), 0.01f);
    for (const auto what : {Listening::ASoloedBand, Listening::ASuggestion, Listening::WhatABandListensTo}) {
        EXPECT_EQ(hosted(what, true), plain);
        EXPECT_NE(hosted(what, false), plain) << "and they do sound while the host plays live";
    }
}
