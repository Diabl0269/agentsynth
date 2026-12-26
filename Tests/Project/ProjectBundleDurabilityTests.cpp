// ProjectBundleDurabilityTests.cpp -- a saved project must open again and hold what the user had: a patch the app's own
// UI can build, a save the disk could not hold, and a sample whose drive was away when the project was last saved.

#include "../UniqueTempDir.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/SamplerModule.h"
#include "PatchDocument.h"
#include "ProjectBundle.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include <gtest/gtest.h>
#include <juce_audio_formats/juce_audio_formats.h>

#if JUCE_MAC || JUCE_LINUX
#include <csignal>
#include <sys/resource.h>
#endif

using synth::ProjectBundle;
using synth::ProjectLoadResult;

namespace {

// Everything a bundle save or load needs next to the graph.
struct Document {
    synth::TimelineDoc timeline;
    synth::PatchDocument patchDocument;
    synth::MacroSet macros;
    synth::MidiRemoteProjectDoc midiRemote;

    ProjectLoadResult save(const juce::File& dir, juce::AudioProcessorGraph& graph) {
        return ProjectBundle::save(dir, graph, timeline, patchDocument, macros, midiRemote);
    }
    ProjectLoadResult load(const juce::File& dir, juce::AudioProcessorGraph& graph) {
        return ProjectBundle::load(dir, graph, timeline, patchDocument, macros, midiRemote);
    }
};

#if JUCE_MAC || JUCE_LINUX
void addFilters(juce::AudioProcessorGraph& graph, int count) {
    for (int i = 0; i < count; ++i) {
        auto node = graph.addNode(std::make_unique<FilterModule>());
        node->properties.set("x", (i % 20) * 300);
        node->properties.set("y", (i / 20) * 300);
    }
}

// While alive, no file of this process can grow past `bytes`: a write beyond it fails as on a full disk. The signal
// the limit raises is ignored. Both are process-wide, so keep the scope to the one call under test.
class ScopedFileSizeLimit {
public:
    explicit ScopedFileSizeLimit(rlim_t bytes) {
        if (getrlimit(RLIMIT_FSIZE, &previousLimit_) != 0)
            return;
        previousHandler_ = std::signal(SIGXFSZ, SIG_IGN);
        rlimit limited = previousLimit_;
        limited.rlim_cur = bytes;
        active_ = setrlimit(RLIMIT_FSIZE, &limited) == 0;
    }
    ~ScopedFileSizeLimit() {
        if (active_)
            setrlimit(RLIMIT_FSIZE, &previousLimit_);
        std::signal(SIGXFSZ, previousHandler_);
    }
    bool isActive() const { return active_; }

private:
    rlimit previousLimit_{};
    void (*previousHandler_)(int) = SIG_DFL;
    bool active_ = false;
};

constexpr rlim_t kDiskRoom = 4096;
constexpr int kBigPatchFilters = 200;
#endif

bool writeShortWav(const juce::File& file) {
    juce::AudioBuffer<float> buffer(1, 1024);
    for (int i = 0; i < buffer.getNumSamples(); ++i)
        buffer.setSample(0, i, 0.5f * (float)i / 1024.0f);
    juce::WavAudioFormat wav;
    std::unique_ptr<juce::FileOutputStream> stream(file.createOutputStream());
    if (stream == nullptr)
        return false;
    std::unique_ptr<juce::AudioFormatWriter> writer(wav.createWriterFor(stream.get(), 44100.0, 1, 16, {}, 0));
    if (writer == nullptr)
        return false;
    stream.release(); // the writer owns it now
    return writer->writeFromAudioSampleBuffer(buffer, 0, buffer.getNumSamples());
}

SamplerModule* findSampler(juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* sampler = dynamic_cast<SamplerModule*>(node->getProcessor()))
            return sampler;
    return nullptr;
}

} // namespace

class ProjectBundleDurabilityTest : public ::testing::Test {
protected:
    void SetUp() override { root = synth::test::makeUniqueTempDir("bundle-durability"); }
    void TearDown() override { root.deleteRecursively(); }

    juce::File bundleDir(const juce::String& name) { return root.getChildFile(name + ProjectBundle::kBundleExtension); }

    juce::File root;
};

// Regression test for FRO3263: a module modulating itself saved fine and the project never opened again.
TEST_F(ProjectBundleDurabilityTest, ASelfModulatingLfoSavesAndOpensAgain) {
    AudioEngine engine;
    auto lfo = engine.getGraph().addNode(std::make_unique<LFOModule>());
    ASSERT_NE(lfo, nullptr);
    engine.addModRouting(lfo->nodeID, 0, lfo->nodeID, 0); // LFO -> its own Rate, as the Mod Matrix wires it

    Document original;
    const auto dir = bundleDir("SelfMod");
    ASSERT_TRUE(original.save(dir, engine.getGraph()).ok);

    juce::AudioProcessorGraph freshGraph;
    Document fresh;
    const auto result = fresh.load(dir, freshGraph);
    ASSERT_TRUE(result.ok) << result.message;

    const auto json = synth::AIStateMapper::graphToJSON(freshGraph);
    const auto* modulations = json.getProperty("modulations", {}).getArray();
    ASSERT_NE(modulations, nullptr);
    ASSERT_EQ(modulations->size(), 1);
    EXPECT_EQ((int)(*modulations)[0].getProperty("source", -1), (int)(*modulations)[0].getProperty("dest", -2));
}

#if JUCE_MAC || JUCE_LINUX

// Regression test for FRO3264: a save on a full disk replaced the good project with a cut-off file and reported
// success.
TEST_F(ProjectBundleDurabilityTest, ASaveTheDiskCannotHoldFailsAndKeepsTheOldProject) {
    juce::AudioProcessorGraph small, big;
    addFilters(small, 3);
    addFilters(big, kBigPatchFilters);
    Document document;
    const auto dir = bundleDir("FullDisk");
    ASSERT_TRUE(document.save(dir, small).ok);
    const auto reference = bundleDir("Reference");
    ASSERT_TRUE(document.save(reference, big).ok);
    ASSERT_GT(reference.getChildFile(ProjectBundle::kProjectFileName).getSize(), (juce::int64)kDiskRoom * 8);

    ProjectLoadResult saved;
    bool limited = false;
    {
        const ScopedFileSizeLimit limit(kDiskRoom);
        limited = limit.isActive();
        if (limited)
            saved = document.save(dir, big);
    }
    ASSERT_TRUE(limited);
    EXPECT_FALSE(saved.ok) << "a save that could not be written must not report success";

    juce::AudioProcessorGraph fresh;
    const auto loaded = document.load(dir, fresh);
    ASSERT_TRUE(loaded.ok) << loaded.message;
    EXPECT_EQ(fresh.getNumNodes(), 3);
}

// Regression test for FRO3264: an autosave on a full disk replaced the good autosave with a cut-off file.
TEST_F(ProjectBundleDurabilityTest, AnAutosaveTheDiskCannotHoldKeepsThePreviousAutosave) {
    juce::AudioProcessorGraph small, big;
    addFilters(small, 3);
    addFilters(big, kBigPatchFilters);
    Document document;
    const auto dir = bundleDir("FullDiskAutosave");
    ASSERT_TRUE(document.save(dir, small).ok);
    const auto autosave = [&](juce::AudioProcessorGraph& graph) {
        return ProjectBundle::saveAutosave(dir, graph, document.timeline, document.patchDocument, document.macros,
                                           /*maxBackups=*/2, document.midiRemote);
    };
    ASSERT_TRUE(autosave(small).ok);

    ProjectLoadResult written;
    bool limited = false;
    {
        const ScopedFileSizeLimit limit(kDiskRoom);
        limited = limit.isActive();
        if (limited)
            written = autosave(big);
    }
    ASSERT_TRUE(limited);
    EXPECT_FALSE(written.ok) << "an autosave that could not be written must not report success";
    ASSERT_TRUE(ProjectBundle::hasAutosave(dir));

    juce::AudioProcessorGraph fresh;
    const auto loaded = ProjectBundle::loadAutosave(dir, fresh, document.timeline, document.patchDocument,
                                                    document.macros, document.midiRemote);
    ASSERT_TRUE(loaded.ok) << loaded.message;
    EXPECT_EQ(fresh.getNumNodes(), 3);
}

#endif

// Regression test for FRO3266: opening a project without its sample and saving it forgot which file it was.
TEST_F(ProjectBundleDurabilityTest, SavingWhileTheSampleIsAwayKeepsItForWhenItReturns) {
    const auto sample = root.getChildFile("drive").getChildFile("vocal.wav");
    ASSERT_TRUE(sample.getParentDirectory().createDirectory());
    ASSERT_TRUE(writeShortWav(sample));

    juce::AudioProcessorGraph original;
    auto node = original.addNode(std::make_unique<SamplerModule>());
    ASSERT_NE(node, nullptr);
    ASSERT_TRUE(dynamic_cast<SamplerModule*>(node->getProcessor())->loadSampleFile(sample));
    Document document;
    const auto dir = bundleDir("MissingSample");
    ASSERT_TRUE(document.save(dir, original).ok);

    const auto away = root.getChildFile("unplugged.wav");
    ASSERT_TRUE(sample.moveFileTo(away));
    juce::AudioProcessorGraph withoutDrive;
    ASSERT_TRUE(document.load(dir, withoutDrive).ok);
    ASSERT_TRUE(document.save(dir, withoutDrive).ok);
    ASSERT_TRUE(away.moveFileTo(sample));

    juce::AudioProcessorGraph reconnected;
    ASSERT_TRUE(document.load(dir, reconnected).ok);
    auto* sampler = findSampler(reconnected);
    ASSERT_NE(sampler, nullptr);
    EXPECT_EQ(sampler->getSampleFilePath(), sample.getFullPathName());
    EXPECT_NE(sampler->getSample(), nullptr);
}
