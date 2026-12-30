// A module whose snapshot ring an LFO moves writes its own parameters from whichever thread renders it: the track
// workers, the single thread and an offline render (as a bounce does) must still give the same samples.
#include "../FakeAudioIODevice.h"
#include "../Modules/Snapshots/SnapshotTestRig.h"
#include "../TestWait.h"
#include <bit>
#include <cstdint>
#include <vector>

namespace {

constexpr int kBlocks = 400;

// Four chains side by side, so the workers have something to share out. Oscillators drone, so every run is alike.
juce::var manyChains() {
    juce::StringArray nodes{R"({"id": 1, "type": "Audio Output", "uuid": "chain-out"})"}, cables, modulations;
    for (int c = 0; c < 4; ++c) {
        const int id = 10 * (c + 1);
        const auto uuid = [c](const char* what) { return "chain-" + juce::String(c) + "-" + what; };
        nodes.add(R"({"id": )" + juce::String(id) + R"(, "type": "Oscillator", "uuid": ")" + uuid("osc") + "\"}");
        nodes.add(R"({"id": )" + juce::String(id + 1) + R"(, "type": "Delay", "uuid": ")" + uuid("delay") +
                  R"(", "snapshots": {"version": 1, "keptOut": [], "items": [
            {"name": "A", "position": [0.0, 0.5, 0.5], "values": {"time": 0.05, "feedback": 0.1, "mix": 0.0}},
            {"name": "B", "position": [1.0, 0.5, 0.5], "values": {"time": 0.4, "feedback": 0.7, "mix": 1.0}}]}})");
        nodes.add(R"({"id": )" + juce::String(id + 2) + R"(, "type": "LFO", "uuid": ")" + uuid("lfo") +
                  R"(", "params": {"mode": false, "rateHz": )" + juce::String(1 + c) + "}}");
        cables.add(R"({"src": )" + juce::String(id) + R"(, "srcPort": 0, "dst": )" + juce::String(id + 1) +
                   R"(, "dstPort": 0})");
        cables.add(R"({"src": )" + juce::String(id + 1) + R"(, "srcPort": 0, "dst": 1, "dstPort": )" +
                   juce::String(c % 2) + "}");
        modulations.add(R"({"source": )" + juce::String(id + 2) + R"(, "sourcePort": 0, "dest": )" +
                        juce::String(id + 1) + R"(, "destPort": 7, "amount": 0.4})");
    }
    return juce::JSON::parse(R"({"nodes": [)" + nodes.joinIntoString(",") + R"(], "connections": [)" +
                             cables.joinIntoString(",") + R"(], "modulations": [)" + modulations.joinIntoString(",") +
                             "]}");
}

struct Heard {
    std::uint64_t hash = 1469598103934665603ull;
    double energy = 0.0;
    bool onWorkers = false;
    void add(const float* left, const float* right, int n) {
        for (const auto* channel : {left, right})
            for (int i = 0; i < n; ++i) {
                hash ^= std::bit_cast<std::uint32_t>(channel[i]);
                hash *= 1099511628211ull;
                energy += (double)channel[i] * channel[i];
            }
    }
};

Heard renderLive(int workers) {
    Heard heard;
    AudioEngine engine;
    synth::test::FakeAudioIODevice fake(2, 2, 0, 0);
    engine.audioDeviceAboutToStart(&fake); // gives the graph its output channels, without which no cable reaches them
    engine.audioDeviceStopped();
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(manyChains(), engine.getGraph(), true, true));
    engine.setTrackWorkerCount(workers);
    engine.audioDeviceAboutToStart(&fake);
    if (workers > 0)
        synth::test::waitUntil([&] { return engine.isTrackWorkerRenderActive(); });
    heard.onWorkers = engine.isTrackWorkerRenderActive();
    std::vector<float> in(512), left(512), right(512);
    const float* inputs[] = {in.data(), in.data()};
    float* outputs[] = {left.data(), right.data()};
    for (int k = 0; k < kBlocks; ++k) {
        engine.audioDeviceIOCallbackWithContext(inputs, 2, outputs, 2, 512, {});
        heard.add(left.data(), right.data(), 512);
    }
    engine.audioDeviceStopped();
    engine.shutdown();
    return heard;
}

Heard renderOffline(double sampleRate) {
    Heard heard;
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    engine.initialise();
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(manyChains(), engine.getGraph(), true, true));
    synth::OfflineTransportDriver driver(engine, sampleRate, 512, 2);
    for (int k = 0; k < kBlocks; ++k) {
        const auto audio = driver.renderBlocks(1);
        heard.add(audio.getReadPointer(0), audio.getReadPointer(1), 512);
    }
    engine.releaseFromHost();
    engine.shutdown();
    return heard;
}

} // namespace

TEST(TrackWorkerSnapshotTest, WorkersOneThreadAndABounceRenderTheSameSamples) {
    const auto single = renderLive(0), multi = renderLive(3);
    EXPECT_GT(single.energy, 1.0);
    EXPECT_FALSE(single.onWorkers);
    EXPECT_TRUE(multi.onWorkers) << "this compared the single path with itself";
    EXPECT_EQ(single.hash, multi.hash);
    EXPECT_EQ(single.hash, renderOffline(synth::test::FakeAudioIODevice(2, 2, 0, 0).getCurrentSampleRate()).hash);
}
