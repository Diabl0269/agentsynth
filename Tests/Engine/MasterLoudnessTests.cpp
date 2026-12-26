// MasterLoudnessTests.cpp (docs/mixer/loudness.md): the live loudness of the master output -- when the whole-song
// number starts, counts, holds and resets, what the engine feeds it, and that an offline render never moves it.
#include "../UniqueTempDir.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Mixer/LoudnessMeter.h"
#include "Mixer/MasterLoudness.h"
#include "Modules/ChannelStripModule.h"
#include "Transport/BounceExporter.h"
#include "Transport/StemExporter.h"
#include <atomic>
#include <cmath>
#include <gtest/gtest.h>
#include <memory>
#include <thread>
#include <vector>

using synth::LoudnessMeter;
using synth::MasterLoudness;

namespace {

constexpr double kRate = 48000.0;
constexpr int kBlock = 480;
constexpr int kBlocksPerSecond = 100;

bool isSilent(float reading) { return reading == LoudnessMeter::kSilence; }

float gainOf(float db) { return std::pow(10.0f, db / 20.0f); }

/** Feeds a MasterLoudness a 1 kHz tone, `db` LUFS in both channels. */
struct Feeder {
    MasterLoudness loudness;
    double phase = 0.0;

    void run(double seconds, float db, bool rolling, double rate = kRate) {
        std::vector<float> block((size_t)kBlock);
        for (int b = 0, blocks = (int)std::lround(seconds * rate / kBlock); b < blocks; ++b) {
            for (auto& sample : block) {
                sample = gainOf(db) * (float)std::sin(phase);
                phase += juce::MathConstants<double>::twoPi * 997.0 / rate;
            }
            loudness.process(block.data(), block.data(), kBlock, rate, rolling);
        }
    }
};

/** A stereo source of a 1 kHz tone. */
class ToneSource : public juce::AudioProcessor {
public:
    explicit ToneSource(float db)
        : AudioProcessor(BusesProperties().withOutput("Out", juce::AudioChannelSet::stereo(), true))
        , gain(gainOf(db)) {}
    const juce::String getName() const override { return "Tone"; }
    void prepareToPlay(double sampleRate, int) override {
        step_ = juce::MathConstants<double>::twoPi * 997.0 / sampleRate;
    }
    void releaseResources() override {}
    void processBlock(juce::AudioBuffer<float>& buffer, juce::MidiBuffer&) override {
        for (int i = 0; i < buffer.getNumSamples(); ++i) {
            for (int ch = 0; ch < buffer.getNumChannels(); ++ch)
                buffer.setSample(ch, i, gain.load() * (float)std::sin(phase_));
            phase_ += step_;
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

    std::atomic<float> gain;

private:
    double phase_ = 0.0;
    double step_ = 0.0;
};

using IOProcessor = juce::AudioProcessorGraph::AudioGraphIOProcessor;

/** A hosted engine playing a tone: Tone -> Channel Strip -> Master -> Audio Output. */
struct ToneRig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    ToneSource* tone = nullptr;

    explicit ToneRig(float db) {
        engine.prepareForHost(kRate, kBlock, 2, 2);
        auto& graph = engine.getGraph();
        auto source = std::make_unique<ToneSource>(db);
        tone = source.get();
        const auto toneNode = graph.addNode(std::move(source));
        const auto strip = graph.addNode(synth::AIStateMapper::createModule("Channel Strip"));
        const auto out = graph.addNode(std::make_unique<IOProcessor>(IOProcessor::audioOutputNode));
        strip->properties.set("uuid", "strip-1");
        const int right = ChannelStripModule::kRightBase;
        graph.addConnection({{toneNode->nodeID, 0}, {strip->nodeID, 0}});
        graph.addConnection({{toneNode->nodeID, 1}, {strip->nodeID, right}});
        graph.addConnection({{strip->nodeID, 0}, {out->nodeID, 0}});
        graph.addConnection({{strip->nodeID, right}, {out->nodeID, 1}});
        engine.refreshNormalling();
    }

    void run(double seconds) {
        juce::AudioBuffer<float> buffer(2, kBlock);
        for (int b = 0, blocks = (int)std::lround(seconds * kBlocksPerSecond); b < blocks; ++b) {
            buffer.clear();
            juce::MidiBuffer midi;
            engine.processHostBlock(buffer, midi);
        }
    }

    MasterLoudness::Reading read() { return engine.getMasterLoudness().read(); }
};

struct TempDir {
    const juce::File root = synth::test::makeUniqueTempDir("MasterLoudnessTests");
    ~TempDir() { root.deleteRecursively(); }
    juce::File child(const juce::String& name) const { return root.getChildFile(name); }
};

synth::BounceOptions fourBeatsAt44k() {
    synth::BounceOptions options;
    options.sampleRate = 44100.0; // not the live rate
    options.blockSize = 512;
    options.numChannels = 2;
    options.startBeat = 0.0;
    options.endBeat = 4.0;
    return options;
}

} // namespace

TEST(MasterLoudnessTest, TheWholeSongNumberCountsOnlyWhileRollingAndShortTermAlwaysRuns) {
    Feeder f;
    f.run(4.0, -20.0f, false);
    EXPECT_NEAR(f.loudness.read().shortTerm, -20.0f, 0.1f);
    EXPECT_TRUE(isSilent(f.loudness.read().integrated));
    f.run(4.0, -20.0f, true);
    EXPECT_NEAR(f.loudness.read().integrated, -20.0f, 0.1f);
}

TEST(MasterLoudnessTest, StopHoldsTheWholeSongNumberAndTheNextPlayStartsItOver) {
    Feeder f;
    f.run(4.0, -14.0f, true);
    const float played = f.loudness.read().integrated;
    ASSERT_NEAR(played, -14.0f, 0.1f);
    f.run(4.0, -40.0f, false);
    EXPECT_EQ(f.loudness.read().integrated, played);
    EXPECT_NEAR(f.loudness.read().shortTerm, -40.0f, 0.1f);

    f.run(0.1, -30.0f, true);
    EXPECT_TRUE(isSilent(f.loudness.read().integrated)) << "a new start forgets the last pass";
    f.run(4.0, -30.0f, true);
    EXPECT_NEAR(f.loudness.read().integrated, -30.0f, 0.2f);
}

TEST(MasterLoudnessTest, AResetReadsAsDoneAtOnceAndIsAppliedAtTheNextPass) {
    Feeder f;
    f.run(4.0, -14.0f, true);
    f.loudness.requestIntegratedReset();
    EXPECT_TRUE(isSilent(f.loudness.read().integrated)) << "before the audio thread has run at all";
    EXPECT_NEAR(f.loudness.read().shortTerm, -14.0f, 0.1f) << "only the whole-song number resets";
    f.run(0.1, -30.0f, true);
    EXPECT_TRUE(isSilent(f.loudness.read().integrated));
    f.run(4.0, -30.0f, true);
    EXPECT_NEAR(f.loudness.read().integrated, -30.0f, 0.2f);
}

TEST(MasterLoudnessTest, EveryReaderSeesTheSameNumberHoweverOftenItIsRead) {
    Feeder f;
    f.run(4.0, -14.0f, true);
    const auto first = f.loudness.read();
    const auto second = f.loudness.read();
    EXPECT_EQ(first.shortTerm, second.shortTerm);
    EXPECT_EQ(first.integrated, second.integrated);
    EXPECT_EQ(first.momentary, second.momentary);
}

// A message thread asks for resets while the audio thread runs: once the last one is asked, no pass may ever publish
// a number that still holds what was counted before it.
TEST(MasterLoudnessTest, ResetsAskedOnAnotherThreadNeverLetTheOldNumberBack) {
    Feeder f;
    f.run(2.0, -10.0f, true);
    std::atomic<bool> stop{false};
    std::atomic<bool> quiet{false};
    std::thread audio([&] {
        while (!stop.load())
            f.run(0.05, quiet.load() ? -40.0f : -10.0f, true);
    });
    for (int i = 0; i < 200; ++i) {
        f.loudness.requestIntegratedReset();
        (void)f.loudness.read();
    }
    quiet.store(true);
    // Let the loud pass in flight end before the reset that must forget it.
    for (float momentary = 0.0f; !(momentary < -35.0f);) {
        std::this_thread::yield();
        momentary = f.loudness.read().momentary;
    }
    f.loudness.requestIntegratedReset();
    for (int i = 0; i < 2000; ++i) {
        const float integrated = f.loudness.read().integrated;
        ASSERT_TRUE(isSilent(integrated) || integrated < -35.0f) << integrated;
    }
    stop.store(true);
    audio.join();
}

TEST(MasterLoudnessTest, AStoppedDeviceReadsSilentAndHoldsTheWholeSongNumber) {
    Feeder f;
    f.run(4.0, -14.0f, true);
    f.loudness.outputStopped();
    EXPECT_TRUE(isSilent(f.loudness.read().shortTerm));
    EXPECT_TRUE(isSilent(f.loudness.read().momentary));
    EXPECT_NEAR(f.loudness.read().integrated, -14.0f, 0.1f);
    f.run(0.5, -30.0f, true);
    EXPECT_LT(f.loudness.read().shortTerm, -30.0f) << "the window started empty, not with the old sound";
}

TEST(MasterLoudnessEngineTest, TheEngineMeasuresItsOutputAndALoopWrapKeepsCounting) {
    ToneRig rig(-12.0f);
    auto& transport = rig.engine.getTransport();
    transport.setLoop(0.0, 4.0, true); // two seconds at 120 BPM
    transport.play();
    rig.run(1.8);
    const auto before = rig.read();
    ASSERT_NEAR(before.integrated, -12.0f, 0.2f);
    rig.tone->gain.store(gainOf(-24.0f)); // so a restart at the wrap would read -24
    rig.run(1.0);
    ASSERT_LT(transport.getPositionSnapshot().ppq, 4.0);
    EXPECT_GT(rig.read().integrated, -16.0f) << "the wrap started the whole-song number over";

    transport.stop();
    rig.run(0.1);
    const float held = rig.read().integrated;
    rig.run(1.0);
    EXPECT_EQ(rig.read().integrated, held);
}

TEST(MasterLoudnessEngineTest, AStoppedTransportStillFeedsShortTerm) {
    ToneRig rig(-12.0f);
    rig.run(4.0);
    EXPECT_NEAR(rig.read().shortTerm, -12.0f, 0.2f);
    EXPECT_TRUE(isSilent(rig.read().integrated));
}

// A mix with nothing wired to the right output is heard on both sides, and must read as loud as it is heard.
TEST(MasterLoudnessEngineTest, ARightOutputThatBorrowsTheLeftIsMeasuredOnBothSides) {
    ToneRig rig(-12.0f);
    auto& graph = rig.engine.getGraph();
    for (const auto& connection : graph.getConnections()) {
        auto* destination = graph.getNodeForId(connection.destination.nodeID);
        if (connection.destination.channelIndex == 1 &&
            dynamic_cast<IOProcessor*>(destination->getProcessor()) != nullptr)
            graph.removeConnection(connection);
    }
    rig.engine.refreshNormalling();
    ASSERT_TRUE(rig.engine.isOutputRightNormalledFromLeft());
    rig.run(4.0);
    EXPECT_NEAR(rig.read().shortTerm, -12.0f, 0.2f);
}

TEST(MasterLoudnessEngineTest, ABounceLeavesTheLiveNumbersAloneAndReportsTheFilesOwn) {
    const juce::ScopedJuceInitialiser_GUI juceInit;
    ToneRig rig(-12.0f);
    rig.engine.getTransport().play();
    rig.run(4.0);
    rig.engine.getTransport().stop();
    rig.run(0.1);
    const auto before = rig.read();
    ASSERT_NEAR(before.integrated, -12.0f, 0.2f);

    rig.tone->gain.store(gainOf(-30.0f));
    const TempDir dir;
    const auto result = synth::BounceExporter::bounce(rig.engine, dir.child("mix.wav"), fourBeatsAt44k());
    ASSERT_TRUE(result.ok) << result.message;
    ASSERT_TRUE(result.integratedLufs.has_value());
    EXPECT_NEAR(*result.integratedLufs, -30.0f, 0.2f);

    const auto after = rig.read();
    EXPECT_EQ(after.integrated, before.integrated);
    EXPECT_EQ(after.shortTerm, before.shortTerm);
    EXPECT_EQ(after.momentary, before.momentary);

    rig.run(0.5);
    EXPECT_EQ(rig.read().integrated, before.integrated) << "still stopped";
    rig.engine.getTransport().play();
    rig.run(4.0);
    EXPECT_NEAR(rig.read().integrated, -30.0f, 0.2f) << "the next Play starts over and is measured again";
}

TEST(MasterLoudnessEngineTest, AStemExportLeavesTheLiveNumbersAlone) {
    const juce::ScopedJuceInitialiser_GUI juceInit;
    ToneRig rig(-12.0f);
    rig.engine.getTransport().play();
    rig.run(4.0);
    rig.engine.getTransport().stop();
    rig.run(0.1);
    const auto before = rig.read();

    rig.tone->gain.store(gainOf(-30.0f));
    const TempDir dir;
    const auto result = synth::StemExporter::exportStems(rig.engine, dir.child("stems"), fourBeatsAt44k());
    ASSERT_TRUE(result.ok) << result.message;
    const auto after = rig.read();
    EXPECT_EQ(after.integrated, before.integrated);
    EXPECT_EQ(after.shortTerm, before.shortTerm);
    rig.run(0.5);
    EXPECT_NE(rig.read().shortTerm, before.shortTerm) << "live sound is measured again";
}

// What the file holds: a 16 or 24-bit file cuts overs off at full scale, a 32-bit float one keeps them.
TEST(MasterLoudnessEngineTest, TheFilesLoudnessIsThatOfTheSamplesInIt) {
    const juce::ScopedJuceInitialiser_GUI juceInit;
    ToneRig rig(12.0f);
    const TempDir dir;
    auto options = fourBeatsAt44k();
    options.bitDepth = 32;
    const auto floating = synth::BounceExporter::bounce(rig.engine, dir.child("float.wav"), options);
    options.bitDepth = 24;
    const auto fixed = synth::BounceExporter::bounce(rig.engine, dir.child("fixed.wav"), options);
    ASSERT_TRUE(floating.integratedLufs.has_value() && fixed.integratedLufs.has_value());
    EXPECT_NEAR(*floating.integratedLufs, 12.0f, 0.2f);
    EXPECT_LT(*fixed.integratedLufs, 3.5f);
}

TEST(MasterLoudnessEngineTest, ASilentFileReportsNoLoudness) {
    const juce::ScopedJuceInitialiser_GUI juceInit;
    ToneRig rig(-120.0f);
    const TempDir dir;
    const auto result = synth::BounceExporter::bounce(rig.engine, dir.child("silent.wav"), fourBeatsAt44k());
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_FALSE(result.integratedLufs.has_value());
}
