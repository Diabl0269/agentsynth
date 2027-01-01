// One map for a whole macro: what must hold before anything else does. The map moves modules that render on different
// threads, and nothing of that may reach what is saved, undone or heard.
#include "../../FakeAudioIODevice.h"
#include "../../TestWait.h"
#include "MacroSnapshotTestRig.h"
#include "Modules/Snapshots/RestingValue.h"
#include <bit>
#include <cstdint>
#include <map>
#include <set>

using namespace snapshot_test;

namespace {

struct Heard {
    std::uint64_t hash = 1469598103934665603ull;
    double energy = 0.0;
    bool onWorkers = false;
    std::set<float> cutoffs, drives;
    void add(const float* left, const float* right, int n) {
        for (const auto* channel : {left, right})
            for (int i = 0; i < n; ++i) {
                hash = (hash ^ std::bit_cast<std::uint32_t>(channel[i])) * 1099511628211ull;
                energy += (double)channel[i] * channel[i];
            }
    }
};

float live(AudioEngine& engine, const char* uuid, const char* id) {
    for (auto* node : engine.getGraph().getNodes())
        if (node->properties["uuid"].toString() == uuid)
            return findParameterByID(node->getProcessor(), id)->getValue();
    return -1.0f;
}

constexpr int kBlocks = 400;

Heard renderLive(const juce::var& patch, int workers) {
    Heard heard;
    AudioEngine engine;
    synth::test::FakeAudioIODevice fake(2, 2, 0, 0);
    engine.audioDeviceAboutToStart(&fake); // gives the graph its output channels
    engine.audioDeviceStopped();
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true));
    engine.publishTimeline(synth::TimelineDoc());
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
        heard.cutoffs.insert(live(engine, "filter", "cutoff"));
        heard.drives.insert(live(engine, "dist", "drive"));
    }
    engine.audioDeviceStopped();
    engine.shutdown();
    return heard;
}

Heard renderOffline(const juce::var& patch, double sampleRate) {
    Heard heard;
    AudioEngine engine{AudioEngine::HostMode::Hosted};
    engine.initialise();
    EXPECT_TRUE(synth::AIStateMapper::applyJSONToGraph(patch, engine.getGraph(), true, true));
    engine.publishTimeline(synth::TimelineDoc());
    synth::OfflineTransportDriver driver(engine, sampleRate, 512, 2);
    for (int k = 0; k < kBlocks; ++k) {
        const auto audio = driver.renderBlocks(1);
        heard.add(audio.getReadPointer(0), audio.getReadPointer(1), 512);
    }
    engine.releaseFromHost();
    engine.shutdown();
    return heard;
}

// Every parameter as the audio thread left it is no use after an undo (a blend may be gliding); where each rests is.
std::map<juce::String, float> resting(MacroRig& rig) {
    std::map<juce::String, float> out;
    for (auto* node : rig.graph().getNodes())
        for (auto* p : node->getProcessor()->getParameters())
            if (auto* ranged = dynamic_cast<juce::RangedAudioParameter*>(p))
                out[node->properties["uuid"].toString() + "/" + ranged->paramID] = synth::restingValueOf(*ranged);
    return out;
}

} // namespace

TEST(MacroSnapshotGateTest, OneRingMovesEveryModuleInTheMacro) {
    MacroRig rig;
    rig.saveTwo();
    ASSERT_NE(rig.mapNode(), nullptr);
    ASSERT_EQ(rig.map().list().size(), 2u);
    for (const float x : {0.0f, 1.0f, 0.0f}) {
        rig.ring().setValueNotifyingHost(x);
        rig.driver->renderBlocks(200);
        EXPECT_NEAR(rig.knob("filter", "cutoff").getValue(),
                    x > 0.5f ? 0.9f : rig.map().list()[0].members.at("filter").values.find("cutoff")[0], 1e-4f);
        EXPECT_NEAR(rig.knob("dist", "mix").getValue(), x, 1e-4f);
        EXPECT_NEAR(synth::restingValueOf(rig.knob("dist", "mix")), x, 1e-4f);
    }
}

TEST(MacroSnapshotGateTest, AStateCaptureUnderAPlayingLfoIsAlwaysTheSameText) {
    MacroRig rig;
    rig.saveTwo();
    rig.ring().setValueNotifyingHost(0.5f);
    rig.modulate();
    const auto first = rig.saved();
    std::set<float> cutoffs, drives;
    for (int k = 0; k < 50; ++k) {
        rig.driver->renderBlocks(3);
        cutoffs.insert(rig.knob("filter", "cutoff").getValue());
        drives.insert(rig.knob("dist", "drive").getValue());
        ASSERT_EQ(rig.saved(), first) << "capture " << k;
    }
    EXPECT_GT(cutoffs.size(), 20u) << "nothing moved, so this proved nothing";
    EXPECT_GT(drives.size(), 20u);
}

TEST(MacroSnapshotGateTest, WorkersOneThreadAndABounceRenderTheSameSamples) {
    MacroRig rig;
    rig.saveTwo();
    rig.ring().setValueNotifyingHost(0.5f);
    rig.modulate();
    const auto patch = juce::JSON::parse(rig.json());
    const double sampleRate = synth::test::FakeAudioIODevice(2, 2, 0, 0).getCurrentSampleRate();
    const auto single = renderLive(patch, 0), multi = renderLive(patch, 3), bounce = renderOffline(patch, sampleRate);
    EXPECT_GT(single.energy, 1.0);
    EXPECT_FALSE(single.onWorkers);
    EXPECT_TRUE(multi.onWorkers) << "this compared the single path with itself";
    EXPECT_GT(multi.cutoffs.size(), 100u);
    EXPECT_GT(multi.drives.size(), 100u);
    EXPECT_EQ(single.hash, multi.hash);
    EXPECT_EQ(single.cutoffs, multi.cutoffs);
    EXPECT_EQ(single.drives, multi.drives);
    EXPECT_EQ(single.hash, bounce.hash);
}

// Every state on the way is compared as text and as raw values, with audio running in between.
TEST(MacroSnapshotGateTest, UndoAndRedoRestoreEveryStepExactly) {
    MacroRig rig;
    std::vector<juce::String> texts;
    std::vector<std::map<juce::String, float>> values;
    const auto note = [&] {
        rig.driver->renderBlocks(40);
        texts.push_back(rig.saved());
        values.push_back(resting(rig));
    };
    const auto change = [&](const std::function<void()>& what) {
        ASSERT_TRUE(rig.edit(what));
        note();
    };
    note();
    rig.save("Closed", 0.0f);
    note();
    change([&] { rig.turn("filter", "cutoff", 0.9f); });
    change([&] { rig.turn("dist", "drive", 0.8f); });
    rig.save("Open", 1.0f);
    note();
    rig.modulate();
    note();
    change([&] { rig.ring().setValueNotifyingHost(0.8f); });
    change([&] { rig.turn("filter", "resonance", 0.66f); }); // goes into "Open"
    change([&] { rig.map().setKeptOut({"dist/drive"}); });
    change([&] { // two to one: the knobs stay where they rest
        auto list = rig.map().list();
        list.erase(list.begin());
        rig.map().setList(list);
    });
    change([&] { rig.turn("filter", "cutoff", 0.25f); });
    change([&] { EXPECT_TRUE(synth::removeMacroSnapshots(rig.graph(), rig.doc, rig.macros, "macro")); });
    EXPECT_EQ(rig.mapNode(), nullptr);

    for (int round = 0; round < 2; ++round) {
        for (int at = (int)texts.size() - 2; at >= 0; --at) {
            ASSERT_TRUE(rig.step(false)) << at;
            EXPECT_EQ(rig.saved(), texts[(size_t)at]) << "undo to " << at;
            rig.driver->renderBlocks(40);
            EXPECT_EQ(rig.saved(), texts[(size_t)at]) << "played after the undo to " << at;
            EXPECT_EQ(resting(rig), values[(size_t)at]) << at;
        }
        for (int at = 1; at < (int)texts.size(); ++at) {
            ASSERT_TRUE(rig.step(true)) << at;
            EXPECT_EQ(rig.saved(), texts[(size_t)at]) << "redo to " << at;
            rig.driver->renderBlocks(40);
            EXPECT_EQ(rig.saved(), texts[(size_t)at]) << "played after the redo to " << at;
            EXPECT_EQ(resting(rig), values[(size_t)at]) << at;
        }
    }
}
