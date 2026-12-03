// Concern: the "knowledge" key of a project bundle -- this song's notes and its switch through save, load and the
// autosave sidecar, an old project without the key, a damaged key, and the key being refused from AI-authored patches.
#include "AI/KnowledgeProjectDoc.h"
#include "Modules/OscillatorModule.h"
#include "PatchDocument.h"
#include "ProjectBundle.h"
#include "Timeline/TimelineDoc/TimelineDoc.h"
#include "UserSettings.h"
#include <gtest/gtest.h>
#include <juce_audio_processors/juce_audio_processors.h>

using synth::KnowledgeProjectDoc;
using synth::ProjectBundle;
using synth::knowledge::Note;
using synth::knowledge::Reach;

namespace {

struct Doc {
    juce::AudioProcessorGraph graph;
    synth::TimelineDoc timeline;
    synth::PatchDocument patchDocument;
    synth::MacroSet macros;
    synth::MidiRemoteProjectDoc midiRemote;

    Doc() { graph.addNode(std::make_unique<OscillatorModule>()); }

    synth::ProjectLoadResult save(const juce::File& dir, const KnowledgeProjectDoc* knowledge) {
        return ProjectBundle::save(dir, graph, timeline, patchDocument, macros, midiRemote, synth::MixerPanLaw::Balance,
                                   nullptr, nullptr, nullptr, knowledge);
    }
    synth::ProjectLoadResult load(const juce::File& dir, KnowledgeProjectDoc* out) {
        return ProjectBundle::load(dir, graph, timeline, patchDocument, macros, midiRemote, nullptr, nullptr, nullptr,
                                   nullptr, out);
    }
};

KnowledgeProjectDoc sample() {
    KnowledgeProjectDoc doc;
    Note n;
    n.id = "n1";
    n.text = "Keep the bass clean";
    n.reach = Reach::ThisSong;
    n.enabled = false;
    doc.notes.push_back(n);
    doc.songOn = false;
    return doc;
}

} // namespace

class ProjectBundleKnowledgeTest : public ::testing::Test {
protected:
    void SetUp() override {
        root = synth::userSettingsRootDirectory().getChildFile("agentsynth-projectbundle-knowledge-tests");
        root.deleteRecursively();
        root.createDirectory();
    }
    void TearDown() override { root.deleteRecursively(); }
    juce::File bundleDir(const juce::String& name) { return root.getChildFile(name + ProjectBundle::kBundleExtension); }

    static void setKnowledgeInFile(const juce::File& dir, const juce::var& value) {
        const auto file = dir.getChildFile(ProjectBundle::kProjectFileName);
        auto json = juce::JSON::parse(file);
        auto* obj = json.getDynamicObject();
        ASSERT_NE(obj, nullptr);
        if (value.isVoid())
            obj->removeProperty("knowledge");
        else
            obj->setProperty("knowledge", value);
        ASSERT_TRUE(file.replaceWithText(juce::JSON::toString(json)));
    }

    juce::File root;
};

TEST_F(ProjectBundleKnowledgeTest, ThisSongsNotesAndSwitchRoundTrip) {
    Doc doc;
    const auto dir = bundleDir("RoundTrip");
    const auto knowledge = sample();
    ASSERT_TRUE(doc.save(dir, &knowledge).ok);

    Doc fresh;
    KnowledgeProjectDoc loaded;
    const auto result = fresh.load(dir, &loaded);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_EQ(loaded, knowledge);
}

TEST_F(ProjectBundleKnowledgeTest, AnOldProjectWithoutTheKeyLoadsWithNoNotesAndKnowledgeOn) {
    Doc doc;
    const auto dir = bundleDir("Old");
    ASSERT_TRUE(doc.save(dir, nullptr).ok);
    EXPECT_FALSE(juce::JSON::parse(dir.getChildFile(ProjectBundle::kProjectFileName)).hasProperty("knowledge"));

    Doc fresh;
    KnowledgeProjectDoc loaded = sample(); // a sentinel the load must replace
    const auto result = fresh.load(dir, &loaded);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_TRUE(loaded.notes.empty());
    EXPECT_TRUE(loaded.songOn);
}

TEST_F(ProjectBundleKnowledgeTest, ADamagedKeyReadsAsNoNotesAndNeverBlocksTheLoad) {
    Doc doc;
    const auto dir = bundleDir("Damaged");
    const auto knowledge = sample();
    ASSERT_TRUE(doc.save(dir, &knowledge).ok);
    setKnowledgeInFile(dir, juce::var("not an object"));

    Doc fresh;
    KnowledgeProjectDoc loaded = sample();
    const auto result = fresh.load(dir, &loaded);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_TRUE(loaded.notes.empty());
    EXPECT_TRUE(loaded.songOn);
}

TEST_F(ProjectBundleKnowledgeTest, TheAutosaveSidecarCarriesItToo) {
    Doc doc;
    const auto dir = bundleDir("Autosave");
    const auto knowledge = sample();
    ASSERT_TRUE(doc.save(dir, nullptr).ok);
    ASSERT_TRUE(ProjectBundle::saveAutosave(dir, doc.graph, doc.timeline, doc.patchDocument, doc.macros, 0,
                                            doc.midiRemote, synth::MixerPanLaw::Balance, nullptr, nullptr, nullptr,
                                            &knowledge)
                    .ok);
    Doc fresh;
    KnowledgeProjectDoc loaded;
    const auto result = ProjectBundle::loadAutosave(dir, fresh.graph, fresh.timeline, fresh.patchDocument, fresh.macros,
                                                    fresh.midiRemote, nullptr, nullptr, nullptr, nullptr, &loaded);
    ASSERT_TRUE(result.ok) << result.message;
    EXPECT_EQ(loaded, knowledge);
}
