// Noise -> Delay -> Audio Output, the Delay holding two snapshots, optionally with an LFO on its Snap X.
#pragma once

#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleBase.h"
#include "Modules/Snapshots/ModuleSnapshots.h"
#include "Transport/OfflineTransportDriver.h"
#include <gtest/gtest.h>
#include <memory>

namespace snapshot_test {

inline constexpr double kSampleRate = 48000.0;
inline constexpr int kBlock = 512;
inline constexpr const char* kDelayUuid = "b0510000-0000-0000-0000-000000000002";
inline constexpr const char* kLfoUuid = "b0510000-0000-0000-0000-000000000004";

inline juce::String patchJson(bool withLfo) {
    juce::String nodes = R"({"id": 1, "type": "Noise", "uuid": "b0510000-0000-0000-0000-000000000001"},
        {"id": 2, "type": "Delay", "uuid": ")" +
                         juce::String(kDelayUuid) + R"(", "params": {"snapX": 0.5, "snapY": 0.5}, "snapshots": {
            "version": 1, "keptOut": [], "items": [
            {"name": "Dry", "position": [0.0, 0.5, 0.5], "values": {"time": 0.1, "feedback": 0.1, "mix": 0.0,
                "tempoSync": 0.0, "timeDiv": 0.0, "pingPong": 0.0, "pan": 0.5}},
            {"name": "Wet", "position": [1.0, 0.5, 0.5], "values": {"time": 0.6, "feedback": 0.8, "mix": 1.0,
                "tempoSync": 0.0, "timeDiv": 0.0, "pingPong": 1.0, "pan": 0.5}}]}},
        {"id": 3, "type": "Audio Output", "uuid": "b0510000-0000-0000-0000-000000000003"})";
    juce::String modulations;
    if (withLfo) {
        nodes << R"(, {"id": 4, "type": "LFO", "uuid": ")" << kLfoUuid
              << R"(", "params": {"mode": false, "rateHz": 3.0}})";
        modulations = R"({"source": 4, "sourcePort": 0, "dest": 2, "destPort": 7, "amount": 0.4})";
    }
    return R"({"nodes": [)" + nodes + R"(], "connections": [
        {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 0}, {"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0}],
        "modulations": [)" +
           modulations + "]}";
}

struct Rig {
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;

    explicit Rig(bool withLfo)
        : Rig(juce::JSON::parse(patchJson(withLfo))) {}
    explicit Rig(const juce::var& patch) {
        engine.initialise();
        EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true));
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kSampleRate, kBlock, 2);
    }
    ~Rig() {
        engine.releaseFromHost();
        engine.shutdown();
    }

    juce::AudioProcessorGraph::Node* node(const char* uuid) {
        for (auto* n : engine.getGraph().getNodes())
            if (n->properties["uuid"].toString() == uuid)
                return n;
        return nullptr;
    }
    ModuleBase& delay() { return dynamic_cast<ModuleBase&>(*node(kDelayUuid)->getProcessor()); }
    synth::ModuleSnapshots& snapshots() { return *delay().getSnapshots(); }
    juce::RangedAudioParameter& param(const juce::String& id) { return *findParameterByID(&delay(), id); }
    juce::String json() { return juce::JSON::toString(synth::AIStateMapper::graphToJSON(engine.getGraph())); }
};

} // namespace snapshot_test
