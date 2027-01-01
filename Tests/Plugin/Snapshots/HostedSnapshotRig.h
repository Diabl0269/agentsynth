// Noise -> a hosted plugin -> Audio Output, the plugin holding two snapshots, optionally with an LFO on its Snap X.
#pragma once

#include "../../StubPluginInstance.h"
#include "../../TestWait.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/Snapshots/HostedSnapshots.h"
#include "Plugin/Hosting/HostedPluginModule.h"
#include "Transport/OfflineTransportDriver.h"
#include <gtest/gtest.h>
#include <memory>
#include <utility>
#include <vector>

namespace hosted_snapshot_test {

using synth::HostedPluginModule;
using synth::HostedSnapshots;
using synth::ModuleSnapshot;
using synth::test::StubParamSpec;

inline constexpr double kSampleRate = 48000.0;
inline constexpr int kBlock = 512;
// With the ring on a snapshot the others still count this little (docs/modules/snapshots.md).
inline constexpr float kFloor = 1.0e-4f;
inline constexpr const char* kPluginUuid = "b0610000-0000-0000-0000-000000000002";
inline constexpr const char* kLfoUuid = "b0610000-0000-0000-0000-000000000004";

/** Its state is every parameter's live value, as a real plugin's is, and restoring it reports them all. */
class ParamStatePlugin : public synth::test::StubPluginInstance {
public:
    explicit ParamStatePlugin(const std::vector<StubParamSpec>& specs)
        : StubPluginInstance(2, 2, "Example Synth", 77, "VST3", specs) {}

    void getStateInformation(juce::MemoryBlock& out) override {
        ++stateReads();
        juce::MemoryOutputStream stream(out, false);
        stream.writeInt(hidden);
        for (auto* p : getParameters())
            stream.writeFloat(p->getValue());
    }
    void setStateInformation(const void* data, int size) override {
        juce::MemoryInputStream stream(data, (size_t)size, false);
        hidden = stream.readInt();
        for (int i = 0; i < getParameters().size() && !stream.isExhausted(); ++i)
            arriving.emplace_back(i, stream.readFloat());
        if (!restoresLate())
            finishRestoring();
    }
    /** Some plugins take their state in later than asked, and report it then. */
    static bool& restoresLate() {
        static bool late = false;
        return late;
    }
    void finishRestoring() {
        for (const auto& [index, value] : std::exchange(arriving, {}))
            getParameters()[index]->setValueNotifyingHost(value);
    }
    static int& stateReads() {
        static int count = 0;
        return count;
    }
    int hidden = 0; // state with no parameter for it
    std::vector<std::pair<int, float>> arriving;
};

inline std::vector<StubParamSpec> specs() {
    return {{"cutoff", "Cutoff", 0.2f},
            {"reso", "Resonance", 0.5f},
            {"mode", "Mode", 0.0f, {true, false, {"Low", "Band", "High"}}},
            {"", "Old Drive", 0.4f},
            {"bypass", "Bypass", 0.0f, {true, true, {}}, true},
            {"locked", "Locked", 0.3f, {false, false, {}}}};
}

inline synth::PluginIdentity identity() {
    synth::PluginIdentity id;
    id.format = "VST3";
    id.name = "Example Synth";
    id.uid = 77;
    return id;
}

/** Two snapshots, left and right, that differ in cutoff, mode and the id-less Old Drive. */
inline juce::String snapshotsJson() {
    return R"({"version": 1, "keptOut": [], "items": [
        {"name": "Dark", "colourIndex": 0, "position": [0.0, 0.5, 0.5], "values": {},
         "plugin": {"cutoff": 0.125, "legacy:3": 0.25, "mode": 0.0}},
        {"name": "Bright", "colourIndex": 1, "position": [1.0, 0.5, 0.5], "values": {},
         "plugin": {"cutoff": 0.875, "legacy:3": 0.75, "mode": 1.0}}]})";
}

inline juce::var patch(bool withLfo, const juce::String& snapshots = snapshotsJson(), float ring = 0.5f) {
    juce::String nodes = R"({"id": 1, "type": "Noise", "uuid": "b0610000-0000-0000-0000-000000000001"},
        {"id": 2, "type": "Hosted Plugin", "uuid": ")" +
                         juce::String(kPluginUuid) + R"(", "params": {"snapX": )" + juce::String(ring) +
                         R"(, "snapY": 0.5}, "state": )" + juce::JSON::toString(identity().toVar()) +
                         (snapshots.isEmpty() ? juce::String() : R"(, "snapshots": )" + snapshots) + R"(},
        {"id": 3, "type": "Audio Output", "uuid": "b0610000-0000-0000-0000-000000000003"})";
    juce::String modulations;
    if (withLfo) {
        nodes << R"(, {"id": 4, "type": "LFO", "uuid": ")" << kLfoUuid
              << R"(", "params": {"mode": false, "rateHz": 3.0}})";
        modulations = R"({"source": 4, "sourcePort": 0, "dest": 2, "destPort": 64, "amount": 0.4})";
    }
    return juce::JSON::parse(R"({"nodes": [)" + nodes + R"(], "connections": [
        {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 0}, {"src": 2, "srcPort": 0, "dst": 3, "dstPort": 0}],
        "modulations": [)" + modulations +
                             "]}");
}

struct Rig {
    synth::test::StubBackend backend;
    synth::HostedPluginBackend::ScopedDefault scoped{&backend};
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    std::unique_ptr<synth::OfflineTransportDriver> driver;

    explicit Rig(const juce::var& json, std::vector<StubParamSpec> params = specs(), bool wait = true) {
        HostedSnapshots::setEchoWindowMs(0);
        synth::SnapshotBlend::setHandWaitSeconds(0.0);
        use(std::move(params));
        engine.initialise();
        EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, engine.getGraph(), true, true));
        if (wait)
            waitForPlugin();
        driver = std::make_unique<synth::OfflineTransportDriver>(engine, kSampleRate, kBlock, 2);
    }
    ~Rig() {
        engine.releaseFromHost();
        engine.shutdown();
        HostedSnapshots::setEchoWindowMs(500);
        synth::SnapshotBlend::setHandWaitSeconds(0.25);
    }

    void use(std::vector<StubParamSpec> params) {
        backend.setFactory([params] { return std::make_unique<ParamStatePlugin>(params); });
    }
    void waitForPlugin() {
        ASSERT_TRUE(synth::test::waitUntil([&] { return module().hasInstance(); }));
    }
    juce::AudioProcessorGraph::Node* node(const char* uuid = kPluginUuid) {
        for (auto* n : engine.getGraph().getNodes())
            if (n->properties["uuid"].toString() == uuid)
                return n;
        return nullptr;
    }
    HostedPluginModule& module() { return dynamic_cast<HostedPluginModule&>(*node()->getProcessor()); }
    ParamStatePlugin& plugin() { return dynamic_cast<ParamStatePlugin&>(*module().getActiveInstanceForEditor()); }
    synth::ModuleSnapshots& snapshots() { return *module().getSnapshots(); }
    HostedSnapshots& hosted() { return *snapshots().hosted(); }
    juce::AudioProcessorParameter& param(int index) { return *plugin().getParameters()[index]; }
    float live(int index) { return param(index).getValue(); }
    /** The value snapshot `s` holds of a parameter; -1 for none. */
    float stored(int s, const juce::String& id) {
        const auto* value = snapshots().list()[(size_t)s].plugin.find(id);
        return value != nullptr ? *value : -1.0f;
    }
    void ring(float x) { findParameterByID(&module(), "snapX")->setValueNotifyingHost(x); }
    void render(int blocks = 1) { driver->renderBlocks(blocks); }
    /** A turn in the plugin's own window. */
    void turn(int index, float value) {
        param(index).beginChangeGesture();
        param(index).setValueNotifyingHost(value);
        param(index).endChangeGesture();
    }
    juce::var json() { return synth::AIStateMapper::graphToJSON(engine.getGraph()); }
    juce::var nodeJson() { return synth::AIStateMapper::nodeToJSON(*node()); }
    juce::String snapshotText() { return juce::JSON::toString(snapshots().toVar()); }
};

// The stub's parameters by index.
enum { kCutoff, kReso, kMode, kDrive, kBypass, kLocked };

} // namespace hosted_snapshot_test
