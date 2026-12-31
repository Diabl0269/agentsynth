// Snapshots on a real plugin: Apple's AUDelay, which every Mac has. Where it cannot be loaded the test is skipped.
// SNAPSHOT_KEEP_AUDIO=<folder> keeps the two renders as WAV files.
#include "HostedSnapshotRig.h"
#include <cmath>
#include <iostream>
#include <utility>
#include <vector>

#if JUCE_MAC

using namespace hosted_snapshot_test;

namespace {

juce::PluginDescription auDelay() {
    juce::PluginDescription d;
    d.name = d.descriptiveName = "AUDelay";
    d.pluginFormatName = "AudioUnit";
    d.category = "Effect";
    d.manufacturerName = "Apple";
    d.version = "1";
    d.fileOrIdentifier = "AudioUnit:Effects/aufx,dely,appl";
    d.numInputChannels = d.numOutputChannels = 2;
    return d;
}

struct RealRig {
    synth::DefaultHostedPluginBackend backend;
    synth::HostedPluginBackend::ScopedDefault scoped{&backend};
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;
    HostedPluginModule* module = nullptr;

    /** White noise into the plugin into the output. */
    RealRig() {
        backend.setKnownPlugins({auDelay()});
        engine.initialise();
        const auto json = juce::JSON::parse(
            R"({"nodes": [{"id": 1, "type": "Noise"},
                {"id": 2, "type": "Hosted Plugin", "state": )" +
            juce::JSON::toString(synth::PluginIdentity::fromDescription(auDelay()).toVar()) + R"(},
                {"id": 3, "type": "Audio Output"}],
                "connections": [{"src": 1, "srcPort": 0, "dst": 2, "dstPort": 0},
                                {"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0}], "modulations": []})");
        EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, engine.getGraph(), true, true));
        for (auto* n : engine.getGraph().getNodes())
            if (auto* hosted = dynamic_cast<HostedPluginModule*>(n->getProcessor()))
                module = hosted;
        synth::test::waitUntil([this] { return module->hasInstance(); });
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kSampleRate, kBlock, 2);
    }
    ~RealRig() {
        engine.releaseFromHost();
        engine.shutdown();
    }
};

/** Loudness in dB of all of `audio` and of what is above about 4 kHz in it. */
std::pair<double, double> loudness(const juce::AudioBuffer<float>& audio) {
    double all = 0.0, high = 0.0, low = 0.0;
    const double a = 1.0 - std::exp(-juce::MathConstants<double>::twoPi * 4000.0 / kSampleRate);
    for (int i = 0; i < audio.getNumSamples(); ++i) {
        const double x = audio.getSample(0, i);
        low += a * (x - low);
        all += x * x;
        high += (x - low) * (x - low);
    }
    const double n = juce::jmax(1, audio.getNumSamples());
    return {10.0 * std::log10(all / n + 1.0e-12), 10.0 * std::log10(high / n + 1.0e-12)};
}

/** With SNAPSHOT_KEEP_AUDIO set to a folder, writes what was measured there, to listen to. */
void keep(const juce::AudioBuffer<float>& audio, const juce::String& name) {
    const auto folder = juce::SystemStats::getEnvironmentVariable("SNAPSHOT_KEEP_AUDIO", {});
    if (folder.isEmpty())
        return;
    const auto file = juce::File(folder).getChildFile(name + ".wav");
    file.deleteFile();
    std::unique_ptr<juce::OutputStream> out(file.createOutputStream());
    juce::WavAudioFormat wav;
    const auto options = juce::AudioFormatWriterOptions()
                             .withSampleRate(kSampleRate)
                             .withNumChannels(audio.getNumChannels())
                             .withBitsPerSample(24);
    if (auto writer = wav.createWriterFor(out, options))
        writer->writeFromAudioSampleBuffer(audio, 0, audio.getNumSamples());
}

} // namespace

TEST(HostedSnapshotsAudioUnit, TheRingMovesItsKnobsAndItsSound) {
    RealRig rig;
    if (!rig.module->hasInstance())
        GTEST_SKIP() << "AUDelay cannot be loaded here";
    const auto params = rig.module->getActiveInstanceForEditor()->getParameters();
    ASSERT_GE(params.size(), 4) << "dry/wet mix, delay time, feedback, lowpass cutoff";
    auto& snapshots = *rig.module->getSnapshots();
    const auto turn = [&](int index, float value) {
        params[index]->beginChangeGesture();
        params[index]->setValueNotifyingHost(value);
        params[index]->endChangeGesture();
    };
    turn(0, 0.0f);
    auto dry = snapshots.capture("Dry");
    turn(0, 1.0f);
    turn(3, 0.02f);
    auto wet = snapshots.capture("Wet and dark");
    dry.position = {0.0f, 0.5f, 0.5f};
    wet.position = {1.0f, 0.5f, 0.5f};
    snapshots.setList({dry, wet});
    ASSERT_EQ(snapshots.hosted()->differing().size(), 2u);

    auto* ring = findParameterByID(rig.module, "snapX");
    std::pair<double, double> heard[2];
    for (int s = 0; s < 2; ++s) {
        ring->setValueNotifyingHost((float)s);
        rig.driver->renderBlocks(300); // the delay line fills
        const auto audio = rig.driver->renderBlocks(300);
        heard[s] = loudness(audio);
        keep(audio, s == 0 ? "snapshot 1 dry" : "snapshot 2 wet and dark");
        EXPECT_NEAR(params[0]->getValue(), s == 0 ? 0.0f : 1.0f, 0.01f) << "snapshot " << s;
    }
    std::cout << "[ measured ] dry: " << heard[0].first << " dB, above 4 kHz " << heard[0].second
              << " dB; wet and dark: " << heard[1].first << " dB, above 4 kHz " << heard[1].second << " dB\n";
    EXPECT_GT(heard[0].first, -60.0);
    EXPECT_GT(heard[1].first, -60.0);
    EXPECT_GT(heard[0].second - heard[1].second, 10.0) << "the lowpass did not follow the ring";
}

#endif
