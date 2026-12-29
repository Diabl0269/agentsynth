// Concern: the sounds a saved snippet brings back: pack sounds by pack and name, the user's recordings copied beside
// the library or named when left out, and nothing at all added to a snippet that holds no sounds.
#include "../../SoundBrowser/LongFormula.h"
#include "Modules/OscillatorModule.h"
#include "Modules/SequencerModule.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "SnippetSoundsTestHelpers.h"
#include "SoundPacks/SoundPackIndex.h"

namespace {

using synth::SnippetManager;
using synth::SnippetSounds;
using namespace snippet_sounds_test;

class SnippetSoundsTest : public SoundsHome {
protected:
    // A snippet of one Sampler holding `file`, attached with or without its recordings.
    juce::var samplerSnippet(const juce::File& file, bool include) {
        juce::AudioProcessorGraph graph;
        added.clear();
        EXPECT_TRUE(add<SamplerModule>(graph).loadSampleFile(file));
        auto snippet = extract(graph);
        juce::String error;
        EXPECT_TRUE(SnippetSounds::attach(snippet, graph, library, include, error)) << error;
        return snippet;
    }
};

TEST(SnippetRecordingLimitTest, IsShownAsTheDocumented200Megabytes) {
    EXPECT_EQ(synth::soundpacks::formatPackSize(SnippetSounds::kMaxRecordingBytes), "200 MB");
}

TEST_F(SnippetSoundsTest, ASnippetWithNoSoundsIsLeftByteForByte) {
    juce::AudioProcessorGraph graph;
    add<OscillatorModule>(graph);
    add<SequencerModule>(graph);
    add<SamplerModule>(graph);
    add<DrumKitModule>(graph);
    add<WavetableOscillatorModule>(graph);
    auto snippet = extract(graph);
    const auto before = juce::JSON::toString(snippet);

    juce::String error;
    ASSERT_TRUE(SnippetSounds::attach(snippet, graph, library, true, error));
    EXPECT_EQ(juce::JSON::toString(snippet), before);
    EXPECT_FALSE(library.getChildFile(SnippetSounds::kAudioDirName).exists());
}

TEST_F(SnippetSoundsTest, AnIncludedRecordingPlaysWithTheOriginalDeleted) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    const auto snippet = samplerSnippet(loop, true);
    EXPECT_FALSE(juce::JSON::toString(snippet).contains(music.getFullPathName())) << "no path is ever stored";
    ASSERT_TRUE(loop.deleteFile());

    juce::AudioProcessorGraph graph;
    EXPECT_TRUE(drop(snippet, graph).isEmpty());
    auto* sampler = dropped<SamplerModule>(graph);
    ASSERT_NE(sampler, nullptr);
    EXPECT_EQ(sampler->getSampleName(), "loop.wav");
    EXPECT_TRUE(juce::File(sampler->getSampleFilePath()).isAChildOf(library));
    EXPECT_TRUE(sampler->getCardViewState().savedWith.empty());
}

TEST_F(SnippetSoundsTest, ALeftOutRecordingIsNamedUntilSomethingElseIsLoaded) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    const auto snippet = samplerSnippet(loop, false);
    EXPECT_FALSE(juce::JSON::toString(snippet).contains(music.getFullPathName()));
    EXPECT_FALSE(library.getChildFile(SnippetSounds::kAudioDirName).exists());

    juce::AudioProcessorGraph graph;
    EXPECT_EQ(drop(snippet, graph), juce::StringArray{"loop.wav"});
    auto* sampler = dropped<SamplerModule>(graph);
    ASSERT_NE(sampler, nullptr);
    EXPECT_TRUE(sampler->getSampleName().isEmpty()) << "even though the file is still on this computer";
    ASSERT_EQ(SnippetSounds::stillMissing(*sampler).size(), 1u);

    ASSERT_TRUE(sampler->loadSampleFile(loop));
    EXPECT_TRUE(SnippetSounds::stillMissing(*sampler).empty());
}

TEST_F(SnippetSoundsTest, ASoundMissingBeforeASaveIsStillNamedAfterIt) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    juce::AudioProcessorGraph first;
    drop(samplerSnippet(loop, false), first);

    added = inserted;
    auto again = extract(first);
    juce::String error;
    ASSERT_TRUE(SnippetSounds::attach(again, first, library, true, error));
    juce::AudioProcessorGraph second;
    EXPECT_EQ(drop(again, second), juce::StringArray{"loop.wav"});
}

TEST_F(SnippetSoundsTest, APackSoundIsStoredByPackAndFoundWhereverThePackLives) {
    const auto snippet = samplerSnippet(root.getChildFile("packs/testpack/keys/a.wav"), false);
    const auto ref = soundsOfFirstNode(snippet).getProperty("sampleFile", {});
    EXPECT_EQ(ref.getProperty("pack", {}).toString(), "testpack");
    EXPECT_EQ(ref.getProperty("path", {}).toString(), "keys/a.wav");

    root.getChildFile("packs").deleteRecursively();
    makePack(root.getChildFile("elsewhere"));
    juce::AudioProcessorGraph graph;
    EXPECT_TRUE(drop(snippet, graph).isEmpty());
    EXPECT_TRUE(
        juce::File(dropped<SamplerModule>(graph)->getSampleFilePath()).isAChildOf(root.getChildFile("elsewhere")));
}

TEST_F(SnippetSoundsTest, APackInstrumentComesBackAndAMissingPackNamesIt) {
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(add<SamplerModule>(graph).loadInstrumentFromPack("testpack", "keys"));
    auto snippet = extract(graph);
    juce::String error;
    ASSERT_TRUE(SnippetSounds::attach(snippet, graph, library, false, error));
    EXPECT_EQ(soundsOfFirstNode(snippet).getProperty("instrumentPack", {}).toString(), "testpack/keys");

    juce::AudioProcessorGraph withPack;
    EXPECT_TRUE(drop(snippet, withPack).isEmpty());
    EXPECT_NE(dropped<SamplerModule>(withPack)->getInstrumentKind(), synth::sampler::InstrumentSource::Kind::None);

    synth::sampler::SoundPackLibrary::setRootsForTests(std::vector<juce::File>{});
    juce::AudioProcessorGraph without;
    EXPECT_EQ(drop(snippet, without), juce::StringArray{"keys"});
}

TEST_F(SnippetSoundsTest, ADrumKitPadRecordingTravelsWithItsPad) {
    const auto kick = music.getChildFile("my kick.wav");
    ASSERT_TRUE(writeTone(kick));
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(add<DrumKitModule>(graph).setPadFile(0, kick));
    auto with = extract(graph);
    auto without = extract(graph);
    juce::String error;
    ASSERT_TRUE(SnippetSounds::attach(with, graph, library, true, error)) << error;
    ASSERT_TRUE(SnippetSounds::attach(without, graph, library, false, error)) << error;
    ASSERT_TRUE(kick.deleteFile());

    juce::AudioProcessorGraph included;
    EXPECT_TRUE(drop(with, included).isEmpty());
    auto* kit = dropped<DrumKitModule>(included);
    ASSERT_NE(kit, nullptr);
    EXPECT_EQ(kit->pad(0).kind, synth::drums::PadKind::File);
    EXPECT_TRUE(juce::File(kit->pad(0).file).isAChildOf(library));

    juce::AudioProcessorGraph left;
    EXPECT_EQ(drop(without, left), juce::StringArray{"my kick.wav"});
    auto* bare = dropped<DrumKitModule>(left);
    EXPECT_NE(bare->pad(0).kind, synth::drums::PadKind::File);
    const auto missing = SnippetSounds::stillMissing(*bare);
    ASSERT_EQ(missing.size(), 1u);
    EXPECT_EQ(missing[0].slot, 0);
}

TEST_F(SnippetSoundsTest, AWavetableFileTravelsToo) {
    const auto table = music.getChildFile("table.wav");
    ASSERT_TRUE(writeTone(table, 2048 * 4));
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(add<WavetableOscillatorModule>(graph).loadWavetableFile(table));
    auto snippet = extract(graph);
    juce::String error;
    ASSERT_TRUE(SnippetSounds::attach(snippet, graph, library, true, error)) << error;
    ASSERT_TRUE(table.deleteFile());

    juce::AudioProcessorGraph into;
    EXPECT_TRUE(drop(snippet, into).isEmpty());
    EXPECT_TRUE(dropped<WavetableOscillatorModule>(into)->getWavetableFile().isAChildOf(library));
}

TEST_F(SnippetSoundsTest, AWavetableFormulaTravelsWithOrWithoutRecordings) {
    using synth::shapes::ShapeFormula;
    const auto text = synth::test::longFormula(ShapeFormula::kMaxLength);
    const auto formula = ShapeFormula::parse(text, ShapeFormula::Variables::xAndW).formula;
    ASSERT_TRUE(formula.has_value());
    for (const bool withRecordings : {true, false}) {
        juce::AudioProcessorGraph graph;
        added.clear();
        add<WavetableOscillatorModule>(graph).setFormula(*formula);
        auto snippet = extract(graph);
        juce::String error;
        ASSERT_TRUE(SnippetSounds::attach(snippet, graph, library, withRecordings, error)) << error;
        juce::AudioProcessorGraph into;
        EXPECT_TRUE(drop(snippet, into).isEmpty());
        EXPECT_EQ(dropped<WavetableOscillatorModule>(into)->getFormulaText(), text);
    }
}

TEST_F(SnippetSoundsTest, FindRecordingsCountsTheUsersFilesButNotPackSounds) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(add<SamplerModule>(graph).loadSampleFile(loop));
    ASSERT_TRUE(add<SamplerModule>(graph).loadSampleFile(loop));
    ASSERT_TRUE(add<SamplerModule>(graph).loadSampleFile(root.getChildFile("packs/testpack/keys/a.wav")));
    const auto found = SnippetSounds::findRecordings(extract(graph), graph);
    EXPECT_EQ(found.count, 1);
    EXPECT_EQ(found.bytes, loop.getSize());
}

TEST_F(SnippetSoundsTest, ASoundsKeyThatPointsOutsideIsNotValidAndLoadsNothing) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    for (const auto& bad : {
             juce::String(R"({"sampleFile":")") + loop.getFullPathName() + R"("})",
             juce::String(R"({"sampleFile":{"pack":"testpack","path":"../../music/loop.wav"}})"),
             juce::String(R"({"sampleFile":{"pack":"testpack","path":"/etc/hosts"}})"),
             juce::String(R"({"sampleFile":{"recording":"../loop.wav"}})"),
             juce::String(R"({"sampleFile":{"recording":"loop.wav","audio":"../x"}})"),
             juce::String(R"({"instrumentSfz":"../x.sfz"})"),
             juce::String(R"({"sampleFolder":"x"})"),
         }) {
        auto snippet = samplerSnippet(loop, false);
        snippet.getProperty("nodes", {})[0].getDynamicObject()->setProperty("sounds", juce::JSON::parse(bad));
        EXPECT_FALSE(SnippetSounds::isValid(snippet)) << bad;
        juce::AudioProcessorGraph graph;
        EXPECT_TRUE(drop(snippet, graph).isEmpty()) << bad;
        EXPECT_TRUE(dropped<SamplerModule>(graph)->getSampleName().isEmpty()) << bad;
    }
}

TEST_F(SnippetSoundsTest, TheInAppCopyKeepsTheNamesOfMissingSounds) {
    const auto loop = music.getChildFile("loop.wav");
    ASSERT_TRUE(writeTone(loop));
    juce::AudioProcessorGraph graph;
    drop(samplerSnippet(loop, false), graph);

    const auto copy = SnippetManager::extractSnippet(graph, inserted, "copy", /*includeExtraState=*/true);
    juce::AudioProcessorGraph pasted;
    inserted = SnippetManager::insertSnippet(copy, pasted, {}, /*includeExtraState=*/true);
    ASSERT_EQ(SnippetSounds::stillMissing(*dropped<SamplerModule>(pasted)).size(), 1u);
}

TEST(SavedSoundViewState, RoundTripsAndKeepsOnlyBareNames) {
    synth::CardViewState state;
    EXPECT_TRUE(state.toVar().isVoid());
    state.savedWith = {{"loop.wav", -1}, {"kick.wav", 3}};
    const auto read = synth::CardViewState::fromVar(state.toVar());
    ASSERT_EQ(read.savedWith.size(), 2u);
    EXPECT_EQ(read.savedWith[1].name, "kick.wav");
    EXPECT_EQ(read.savedWith[1].slot, 3);

    const auto hostile = synth::savedSoundsFromVar(
        juce::JSON::parse(R"([{"name":"../../etc/passwd","slot":99},{"name":""},{"slot":1}])"));
    ASSERT_EQ(hostile.size(), 1u);
    EXPECT_FALSE(hostile[0].name.containsChar('/'));
    EXPECT_FALSE(hostile[0].name.startsWithChar('.'));
    EXPECT_EQ(hostile[0].slot, 31);
}

} // namespace
