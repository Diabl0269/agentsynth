// The eight patterns as saved state: every clip field survives the graph and a project on disk, and nothing in a
// damaged file can crash the load.

#include "../../UniqueTempDir.h"
#include "DrumSequencerTestSupport.h"
#include "Modules/Envelope/NoteLength.h"
#include "PatchDocument.h"
#include "ProjectBundle.h"
#include "SnippetManager.h"
#include "Timeline/TimelineDoc/ClipVar.h"
#include <limits>

using namespace drumseqtest;
using synth::AIStateMapper;
using synth::DrumSequencerModule;

namespace {

/** A clip with every setting the drum grid can write away from its default. */
synth::Clip richClip() {
    PatternDoc p(3.0);
    p.doc.setClipName(p.clip, "Verse \"A\"");
    p.doc.setClipStepsPerBar(p.clip, 32);
    const auto hit = p.add(0.5, kSnare, 77, 0.3);
    p.doc.setNoteChance(hit, 60);
    p.doc.setNoteRepeat(hit, 3, true);
    p.doc.setNoteNudge(hit, -0.25);
    p.doc.setNoteCondition(hit, 2, 4);
    p.doc.setNoteMuted(p.add(1.0, kKick), true);
    p.doc.setClipDrumStep(p.clip, {synth::NoteKind::triplet, 16});
    p.doc.setClipSwing(p.clip, 0.61);
    p.doc.setClipHumanise(p.clip, 0.35);
    p.doc.setClipRowLength(p.clip, kHat, 7);
    p.doc.setClipRowSwing(p.clip, kHat, 0.7);
    p.doc.setClipPitchMuted(p.clip, kKick, true);
    p.doc.setClipPitchSoloed(p.clip, kSnare, true);
    p.doc.setClipDrumStyle(p.clip, 3);
    p.doc.setClipControllerLane(p.clip, 1, {{0.0, 10}, {1.0, 90}});
    return p.get();
}

juce::String text(const synth::Clip& clip) { return juce::JSON::toString(synth::clipToVar(clip)); }
juce::String text(const DrumSequencerModule& module) { return juce::JSON::toString(module.getExtraState()); }

void fill(DrumSequencerModule& module) {
    ASSERT_TRUE(module.setPatternClip(0, basicBeat()));
    ASSERT_TRUE(module.setPatternClip(6, richClip()));
    module.setDrumAmounts(6, kSnare, {0.8f, 0.4f});
}

DrumSequencerModule* sequencerIn(juce::AudioProcessorGraph& graph) {
    for (auto* node : graph.getNodes())
        if (auto* module = dynamic_cast<DrumSequencerModule*>(node->getProcessor()))
            return module;
    return nullptr;
}

} // namespace

TEST(DrumSequencerState, EveryClipFieldSurvives) {
    DrumSequencerModule module;
    const auto clip = richClip();
    ASSERT_TRUE(module.setPatternClip(2, clip));
    auto expected = clip;
    expected.id = module.getPattern(2).clip.id; // a pattern has no clip id of its own
    EXPECT_EQ(text(module.getPattern(2).clip), text(expected)) << "storing a clip changes nothing in it";

    DrumSequencerModule loaded;
    loaded.setExtraState(juce::JSON::parse(text(module)));
    EXPECT_EQ(text(loaded), text(module));
    EXPECT_EQ(loaded.getBank().seed, module.getBank().seed) << "Variation must roll the same after a reload";
}

TEST(DrumSequencerState, AClipBuiltByHandGetsWhatAProjectNeeds) {
    synth::Clip clip; // no ids at all, notes out of order
    clip.startBeat = 12.0;
    clip.linkGroup = 4;
    for (const double beat : {2.0, 0.0, 1.0}) {
        synth::MidiNote note;
        note.startBeat = beat;
        note.pitch = kKick;
        clip.notes.push_back(note);
    }
    DrumSequencerModule module, loaded;
    ASSERT_TRUE(module.setPatternClip(0, clip));
    const auto& stored = module.getPattern(0).clip;
    EXPECT_EQ(stored.startBeat, 0.0);
    EXPECT_EQ(stored.linkGroup, 0);
    ASSERT_EQ(stored.notes.size(), 3u);
    EXPECT_EQ(stored.notes[0].startBeat, 0.0);
    loaded.setExtraState(module.getExtraState());
    EXPECT_EQ(loaded.getPattern(0).clip.notes.size(), 3u);
}

TEST(DrumSequencerState, AClipThatCannotBeAPatternIsRefusedAndChangesNothing) {
    DrumSequencerModule module;
    ASSERT_TRUE(module.setPatternClip(0, basicBeat()));
    const auto before = text(module);
    auto endless = basicBeat();
    endless.lengthBeats = std::numeric_limits<double>::infinity();
    auto badNote = basicBeat();
    badNote.notes[0].startBeat = std::numeric_limits<double>::quiet_NaN();
    EXPECT_FALSE(module.setPatternClip(0, endless));
    EXPECT_FALSE(module.setPatternClip(0, badNote));
    EXPECT_FALSE(module.setPatternClip(8, basicBeat()));
    EXPECT_FALSE(module.setPatternClip(-1, basicBeat()));
    EXPECT_EQ(text(module), before);
}

TEST(DrumSequencerState, APatternIsAtMost256Steps) {
    auto clip = basicBeat();
    clip.lengthBeats = 500.0;
    DrumSequencerModule module;
    ASSERT_TRUE(module.setPatternClip(0, clip));
    EXPECT_DOUBLE_EQ(module.getPattern(0).clip.lengthBeats, 64.0);
}

TEST(DrumSequencerState, DamagedDataLoadsAsEmptyPatterns) {
    std::vector<juce::var> states{5, 0.5, true, "x"};
    for (const char* json : {"{}", "[]", R"({"patterns": 3})", R"({"patterns": [null, 4, "x", {}, []]})",
                             R"({"patterns": [{"clip": {"id": 1}}]})", R"({"seed": "abc", "patterns": [{"clip": 7}]})",
                             R"({"patterns": [{"clip": {"id": 1, "startBeat": 0, "lengthBeats": -4, "notes": []}}]})",
                             R"({"patterns": [{"drums": [{"pitch": 900, "density": "x"}]}]})"})
        states.push_back(juce::JSON::parse(json));
    for (const auto& state : states) {
        const auto json = juce::JSON::toString(state, true);
        Rig rig;
        ASSERT_TRUE(rig.seq.setPatternClip(0, basicBeat()));
        rig.renderTo(1000);
        rig.seq.setExtraState(state);
        for (int i = 0; i < synth::kDrumSequencerPatterns; ++i) {
            EXPECT_TRUE(rig.seq.getPattern(i).clip.notes.empty()) << json;
            EXPECT_DOUBLE_EQ(rig.seq.getPattern(i).clip.lengthBeats, 4.0) << json;
        }
        rig.renderTo(kBar);
        rig.expectNothingHangs();
    }
}

TEST(DrumSequencerState, OneDamagedPatternLeavesTheOthers) {
    DrumSequencerModule module;
    fill(module);
    auto state = juce::JSON::parse(text(module));
    state.getProperty("patterns", {}).getArray()->set(0, "broken");
    module.setExtraState(state);
    EXPECT_TRUE(module.getPattern(0).clip.notes.empty());
    EXPECT_EQ(module.getPattern(6).clip.notes.size(), 2u);
    EXPECT_FLOAT_EQ(module.getPattern(6).amountsFor(kSnare).density, 0.8f);
}

TEST(DrumSequencerState, ItSurvivesAProjectOnDisk) {
    juce::AudioProcessorGraph graph, loaded;
    auto node = graph.addNode(std::make_unique<DrumSequencerModule>());
    auto& module = *dynamic_cast<DrumSequencerModule*>(node->getProcessor());
    fill(module);
    synth::TimelineDoc timeline, loadedTimeline;
    synth::PatchDocument patch, loadedPatch;
    synth::MacroSet macros, loadedMacros;
    synth::MidiRemoteProjectDoc remote, loadedRemote;
    const auto dir = synth::test::uniqueTempPath("drum-sequencer", synth::ProjectBundle::kBundleExtension);
    const auto saved = synth::ProjectBundle::save(dir, graph, timeline, patch, macros, remote);
    ASSERT_TRUE(saved.ok) << saved.message;
    const auto result =
        synth::ProjectBundle::load(dir, loaded, loadedTimeline, loadedPatch, loadedMacros, loadedRemote);
    dir.deleteRecursively();
    ASSERT_TRUE(result.ok) << result.message;
    auto* back = sequencerIn(loaded);
    ASSERT_NE(back, nullptr);
    EXPECT_EQ(text(*back), text(module));
}

TEST(DrumSequencerState, ACopyCarriesItAndAModelCannotCreateOne) {
    juce::AudioProcessorGraph graph, copy, untrusted;
    auto node = graph.addNode(std::make_unique<DrumSequencerModule>());
    fill(*dynamic_cast<DrumSequencerModule*>(node->getProcessor()));
    const auto snippet = synth::SnippetManager::extractSnippet(graph, {node->nodeID}, "Beat", true);
    ASSERT_EQ(synth::SnippetManager::insertSnippet(snippet, copy, {}, true).size(), 1u);
    EXPECT_EQ(text(*sequencerIn(copy)), text(*sequencerIn(graph)));

    EXPECT_FALSE(AIStateMapper::applyJSONToGraph(AIStateMapper::graphToJSON(graph), untrusted, true, false));
    EXPECT_FALSE(AIStateMapper::authorableModuleTypes().contains("Drum Sequencer"));
    EXPECT_FALSE(AIStateMapper::getModuleCatalogJson().contains("Drum Sequencer"));
    EXPECT_FALSE(AIStateMapper::getModuleSchema().contains("Drum Sequencer"));
}
