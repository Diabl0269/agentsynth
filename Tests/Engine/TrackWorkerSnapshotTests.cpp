// A module whose snapshot ring an LFO moves writes its own parameters from whichever thread renders it: the track
// workers, the single thread and an offline render (as a bounce does) must still give the same samples.
#include "../FakeAudioIODevice.h"
#include "../Modules/Snapshots/SnapshotTestRig.h"
#include "../TestWait.h"
#include "Modules/Shapes/MorphNoteDots.h"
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

// The same, with notes that move the ring: three voices of a poly Filter, each on a snapshot drawn at random.
juce::var chainsOfVoices() {
    juce::StringArray nodes{R"({"id": 1, "type": "Audio Output", "uuid": "voices-out"})"}, cables;
    for (int c = 0; c < 4; ++c) {
        const int id = 10 * (c + 1);
        const auto uuid = [c](const char* what) { return "voices-" + juce::String(c) + "-" + what; };
        nodes.add(R"({"id": )" + juce::String(id) + R"(, "type": "Oscillator", "uuid": ")" + uuid("osc") +
                  R"(", "params": {"waveform": 2, "octave": )" + juce::String(c - 1) + "}}");
        nodes.add(R"({"id": )" + juce::String(id + 1) + R"(, "type": "Filter", "uuid": ")" + uuid("filter") +
                  R"(", "params": {"poly": true}, "snapshots": {"version": 1, "keptOut": [],
            "perNote": {"version": 1, "mode": "random", "smoothness": 0.8, "keys": []}, "items": [
            {"name": "A", "position": [0.0, 0.2, 0.5], "values": {"cutoff": 0.2, "resonance": 0.1, "drive": 0.0}},
            {"name": "B", "position": [1.0, 0.4, 0.5], "values": {"cutoff": 0.9, "resonance": 0.7, "drive": 0.5}},
            {"name": "C", "position": [0.4, 1.0, 0.5], "values": {"cutoff": 0.5, "resonance": 0.9, "drive": 1.0}}]}})");
        const auto cable = [&](int from, int fromPort, int to, int toPort) {
            cables.add(R"({"src": )" + juce::String(from) + R"(, "srcPort": )" + juce::String(fromPort) +
                       R"(, "dst": )" + juce::String(to) + R"(, "dstPort": )" + juce::String(toPort) + "}");
        };
        for (int voice = 0; voice < 3; ++voice) {
            cable(id, 0, id + 1, voice);
            cable(id + 1, voice, 1, (c + voice) % 2);
        }
    }
    return juce::JSON::parse(R"({"nodes": [)" + nodes.joinIntoString(",") + R"(], "connections": [)" +
                             cables.joinIntoString(",") + "]}");
}

bool aVoiceIsOnItsOwnSnapshot(AudioEngine& engine) {
    for (auto* node : engine.getGraph().getNodes())
        if (const auto* snapshots = synth::snapshotsOf(node->getProcessor()))
            for (const auto& dot : snapshots->noteDots())
                if (dot.sounding && dot.shape >= 0)
                    return true;
    return false;
}

struct Heard {
    std::uint64_t hash = 1469598103934665603ull;
    double energy = 0.0;
    bool onWorkers = false;
    bool ownSnapshots = false;
    void add(const float* left, const float* right, int n) {
        for (const auto* channel : {left, right})
            for (int i = 0; i < n; ++i) {
                hash ^= std::bit_cast<std::uint32_t>(channel[i]);
                hash *= 1099511628211ull;
                energy += (double)channel[i] * channel[i];
            }
    }
};

Heard renderLive(const juce::var& patch, int workers) {
    Heard heard;
    AudioEngine engine;
    synth::test::FakeAudioIODevice fake(2, 2, 0, 0);
    engine.audioDeviceAboutToStart(&fake); // gives the graph its output channels, without which no cable reaches them
    engine.audioDeviceStopped();
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true));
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
    heard.ownSnapshots = aVoiceIsOnItsOwnSnapshot(engine);
    engine.audioDeviceStopped();
    engine.shutdown();
    return heard;
}

Heard renderOffline(const juce::var& patch, double sampleRate) {
    Heard heard;
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    engine.initialise();
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true));
    synth::OfflineTransportDriver driver(engine, sampleRate, 512, 2);
    for (int k = 0; k < kBlocks; ++k) {
        const auto audio = driver.renderBlocks(1);
        heard.add(audio.getReadPointer(0), audio.getReadPointer(1), 512);
    }
    heard.ownSnapshots = aVoiceIsOnItsOwnSnapshot(engine);
    engine.releaseFromHost();
    engine.shutdown();
    return heard;
}

} // namespace

TEST(TrackWorkerSnapshotTest, WorkersOneThreadAndABounceRenderTheSameSamples) {
    const double sampleRate = synth::test::FakeAudioIODevice(2, 2, 0, 0).getCurrentSampleRate();
    for (const bool voices : {false, true}) {
        SCOPED_TRACE(voices ? "notes move the ring" : "an LFO moves the ring");
        const auto patch = voices ? chainsOfVoices() : manyChains();
        const auto single = renderLive(patch, 0), multi = renderLive(patch, 3),
                   bounce = renderOffline(patch, sampleRate);
        EXPECT_GT(single.energy, 1.0);
        EXPECT_FALSE(single.onWorkers);
        EXPECT_TRUE(multi.onWorkers) << "this compared the single path with itself";
        EXPECT_EQ(single.hash, multi.hash);
        EXPECT_EQ(single.hash, bounce.hash);
        for (const auto* heard : {&single, &multi, &bounce})
            EXPECT_EQ(heard->ownSnapshots, voices);
    }
}
