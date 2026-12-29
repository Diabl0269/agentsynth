// WavetableOscillatorModuleLongFormulaTests.cpp
// A formula too long to work out between two frames of the display: its table is made on a worker, the oscillator goes
// on with the sound it had until then, and whatever replaces the formula meanwhile wins.

#include "../../SoundBrowser/LongFormula.h"
#include "../../TestWait.h"
#include "AI/AIStateMapper/AIStateMapper.h"
#include "AudioEngine/AudioEngine.h"
#include "Modules/ModuleFileStateKeys.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "Project/DeferredAssetLoads.h"
#include "Transport/OfflineTransportDriver.h"
#include "WavetableOscillatorModuleTestFixture.h"
#include <atomic>
#include <thread>

namespace {

// Each test its own: a table made before is there at once.
juce::String freshLongFormula() {
    static int seed = 100;
    return synth::test::longFormula(2000, true, ++seed);
}

synth::shapes::ShapeFormula formulaOf(const juce::String& text) {
    const auto parsed = synth::shapes::ShapeFormula::parse(text, synth::shapes::ShapeFormula::Variables::xAndW);
    EXPECT_TRUE(parsed.formula.has_value()) << parsed.problem;
    return *parsed.formula;
}

void playFormula(WavetableOscillatorModule& module, const juce::String& text) {
    module.setFormula(formulaOf(text));
    setChoice(module, "table", WavetableOscillatorModule::kLoadedTableChoice);
}

std::vector<float> frameAt(WavetableOscillatorModule& module, float position) {
    std::vector<float> out;
    module.getDisplayWaveformAt(out, 256, position);
    return out;
}

juce::var stateWithFormula(const juce::String& text) {
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    state->setProperty(synth::module_file_keys::kWavetableFormula, text);
    return juce::var(state.get());
}

} // namespace

TEST_F(WavetableOscillatorModuleTest, ALongFormulaKeepsTheOldSoundUntilItsTableIsMade) {
    playFormula(*module, "sin(pi*x)");
    const auto before = frameAt(*module, 0.0f);
    const auto text = freshLongFormula();
    module->setFormula(formulaOf(text));
    EXPECT_EQ(frameAt(*module, 0.0f), before);
    EXPECT_EQ(module->getNumFrames(), 1);
    EXPECT_GT(rms(render(*module, 13, 4), 0), 0.05f) << "it never falls silent";
    EXPECT_EQ(module->getFormulaText(), text) << "a save or an undo made now already has the new formula";
    EXPECT_EQ(module->getExtraState()[synth::module_file_keys::kWavetableFormula].toString(), text);

    EXPECT_TRUE(synth::test::waitUntil([&] { return module->getWavetableName() == text; }));
    EXPECT_EQ(module->getNumFrames(), WavetableOscillatorModule::kBuiltInFrames);
    EXPECT_NE(frameAt(*module, 0.0f), before);
}

TEST_F(WavetableOscillatorModuleTest, TheFirstLongFormulaKeepsTheTablePickedInTheMenu) {
    setChoice(*module, "table", WavetableOscillatorModule::kNumBuiltIns - 1);
    const auto digital = frameAt(*module, 0.5f);
    playFormula(*module, freshLongFormula());
    EXPECT_EQ(frameAt(*module, 0.5f), digital);
    module->finishBackgroundWork();
    EXPECT_NE(frameAt(*module, 0.5f), digital);
}

TEST_F(WavetableOscillatorModuleTest, ARestoredLongFormulaIsSilentNotAnotherSoundUntilItsTableIsMade) {
    setChoice(*module, "table", WavetableOscillatorModule::kLoadedTableChoice);
    module->setExtraState(stateWithFormula(freshLongFormula()));
    EXPECT_EQ(rms(render(*module, 13, 4), 0), 0.0f);
    module->finishBackgroundWork();
    EXPECT_GT(rms(render(*module, 13, 4), 0), 0.05f);
}

// Its first and last frame are what the two sums give as formulas of their own.
TEST_F(WavetableOscillatorModuleTest, ALongSumMorphsIntoAnotherAlongTheTable) {
    const auto text = synth::test::longMorphingFormula(42000);
    const auto from = text.upToFirstOccurrenceOf("+w*(", false, false);
    const auto change = text.fromFirstOccurrenceOf("+w*(", false, false).dropLastCharacters(1);
    playFormula(*module, text);
    EXPECT_EQ(module->getExtraState()[synth::module_file_keys::kWavetableFormula].toString(), text);
    module->finishBackgroundWork();
    ASSERT_EQ(module->getNumFrames(), WavetableOscillatorModule::kBuiltInFrames);
    const auto expectSameShape = [&](float position, const juce::String& expected) {
        WavetableOscillatorModule other;
        playFormula(other, expected);
        other.finishBackgroundWork();
        const auto a = frameAt(*module, position), b = frameAt(other, 0.0f);
        double ab = 0.0, aa = 0.0, bb = 0.0;
        for (size_t i = 0; i < a.size(); ++i) {
            ab += a[i] * b[i];
            aa += a[i] * a[i];
            bb += b[i] * b[i];
        }
        EXPECT_GT(ab / std::sqrt(aa * bb), 0.99999) << position; // each table has a loudness of its own
    };
    expectSameShape(0.0f, from);
    expectSameShape(1.0f, from + "+" + change);
}

TEST_F(WavetableOscillatorModuleTest, TheLatestOfTwoLongFormulasWins) {
    const auto first = freshLongFormula(), second = freshLongFormula();
    playFormula(*module, first);
    playFormula(*module, second);
    module->finishBackgroundWork();
    EXPECT_EQ(module->getWavetableName(), second);
    synth::test::flushMessageQueue();
    EXPECT_EQ(module->getWavetableName(), second);
    playFormula(*module, freshLongFormula());
    playFormula(*module, "x");
    synth::test::flushMessageQueue();
    EXPECT_EQ(module->getWavetableName(), "x") << "a short one replaces a long one still being made";
}

TEST_F(WavetableOscillatorModuleTest, AnUndoWhileTheTableIsMadeTakesTheFormulaAway) {
    const auto before = module->getExtraState();
    playFormula(*module, freshLongFormula());
    module->setExtraState(before);
    module->finishBackgroundWork();
    synth::test::flushMessageQueue();
    EXPECT_TRUE(module->getFormulaText().isEmpty());
    EXPECT_FALSE(module->hasLoadedWavetable());
}

TEST_F(WavetableOscillatorModuleTest, AFileReplacesALongFormulaOnlyWhenItLoads) {
    const auto file = writeWavetableFile("agentsynth_wt_long_formula.wav", 6);
    ASSERT_TRUE(module->loadWavetableFile(file));
    const auto text = freshLongFormula();
    playFormula(*module, text);
    EXPECT_EQ(module->getWavetableFile(), juce::File()) << "the file's table still sounds, but it is not the one saved";
    EXPECT_FALSE(module->loadWavetableFile(file.getSiblingFile("not-there.wav")));
    module->finishBackgroundWork();
    EXPECT_EQ(module->getWavetableName(), text);

    playFormula(*module, freshLongFormula());
    ASSERT_TRUE(module->loadWavetableFile(file));
    module->finishBackgroundWork();
    synth::test::flushMessageQueue();
    EXPECT_EQ(module->getWavetableFile(), file);
    EXPECT_EQ(module->getNumFrames(), 6);
    file.deleteFile();
}

TEST_F(WavetableOscillatorModuleTest, DeletingTheOscillatorWhileTheTableIsMadeIsHarmless) {
    for (int i = 0; i < 5; ++i) {
        WavetableOscillatorModule gone;
        playFormula(gone, freshLongFormula());
    }
    synth::test::flushMessageQueue();
}

TEST_F(WavetableOscillatorModuleTest, AFormulaMadeAMomentAgoIsThereAtOnce) {
    const auto text = freshLongFormula();
    playFormula(*module, text);
    module->finishBackgroundWork();
    WavetableOscillatorModule pasted;
    pasted.setExtraState(module->getExtraState());
    setChoice(pasted, "table", WavetableOscillatorModule::kLoadedTableChoice);
    EXPECT_EQ(pasted.getWavetableName(), text);
    EXPECT_EQ(frameAt(pasted, 0.5f), frameAt(*module, 0.5f));
}

TEST_F(WavetableOscillatorModuleTest, TheLongestFormulaSurvivesTheGraphJsonWhole) {
    const auto text = synth::test::longFormula(synth::shapes::ShapeFormula::kMaxLength);
    juce::AudioProcessorGraph source, restored;
    auto node = source.addNode(std::make_unique<WavetableOscillatorModule>());
    playFormula(*dynamic_cast<WavetableOscillatorModule*>(node->getProcessor()), text);
    const auto json = juce::JSON::parse(juce::JSON::toString(synth::AIStateMapper::graphToJSON(source)));
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, restored, /*clearExisting=*/true, /*trusted=*/true));
    EXPECT_EQ(dynamic_cast<WavetableOscillatorModule*>(restored.getNodes()[0]->getProcessor())->getFormulaText(), text);
}

TEST_F(WavetableOscillatorModuleTest, TheModelSeesOnlyTheStartOfALongFormula) {
    juce::AudioProcessorGraph graph;
    auto node = graph.addNode(std::make_unique<WavetableOscillatorModule>());
    auto& wavetable = *dynamic_cast<WavetableOscillatorModule*>(node->getProcessor());
    const auto text = freshLongFormula();
    playFormula(wavetable, text);
    const auto shown = synth::AIStateMapper::graphToJSON(graph, /*forModel=*/true)["nodes"][0]["state"];
    EXPECT_EQ(shown[synth::module_file_keys::kWavetableFormula].toString(), text.substring(0, 200) + "...");
    EXPECT_EQ(wavetable.getFormulaText(), text);
}

// A plugin host may restore a session on a thread of its own while the message thread brings a table in.
TEST_F(WavetableOscillatorModuleTest, RestoringOnAnotherThreadIsSafe) {
    setChoice(*module, "table", WavetableOscillatorModule::kLoadedTableChoice);
    for (int i = 0; i < 20; ++i) {
        const auto first = freshLongFormula(), second = freshLongFormula();
        std::atomic<bool> restored{false};
        std::thread host([&] {
            module->setExtraState(stateWithFormula(first));
            juce::Thread::sleep(i % 5 * 3); // the table of the first arrives now and then, and now and then not
            module->setExtraState(stateWithFormula(second));
            restored = true;
        });
        EXPECT_TRUE(synth::test::waitUntil([&] { return restored.load(); }));
        host.join();
        EXPECT_TRUE(synth::test::waitUntil([&] { return module->getWavetableName() == second; }));
    }
}

TEST_F(WavetableOscillatorModuleTest, FinishingOnAnotherThreadGivesTheSoundThereAndTheDisplayLater) {
    setChoice(*module, "table", WavetableOscillatorModule::kLoadedTableChoice);
    const auto text = freshLongFormula();
    module->setExtraState(stateWithFormula(text));
    std::thread([&] { module->finishBackgroundWork(); }).join();
    EXPECT_GT(rms(render(*module, 13, 4), 0), 0.05f);
    EXPECT_TRUE(synth::test::waitUntil([&] { return module->getWavetableName() == text; }));
    EXPECT_GT(rms(render(*module, 13, 4), 0), 0.05f);
}

// While a project opens the table is one of its loads: the project counts as loading until it is there.
TEST_F(WavetableOscillatorModuleTest, InAProjectOpenALongFormulaIsOneOfItsLoads) {
    synth::DeferredAssetLoads loads;
    loads.holdDecodesForTest(true);
    const auto text = freshLongFormula();
    setChoice(*module, "table", WavetableOscillatorModule::kLoadedTableChoice);
    {
        const synth::DeferredAssetLoads::Scope scope(&loads);
        module->setExtraState(stateWithFormula(text));
    }
    EXPECT_EQ(loads.pendingOwners(), std::vector<const void*>{module.get()});
    EXPECT_NE(module->getWavetableName(), text);
    loads.finishAllForTest();
    EXPECT_FALSE(loads.hasPending());
    EXPECT_EQ(module->getWavetableName(), text);
}

// No message runs between the restore and the render, as in a render started from the command line.
TEST(WavetableLongFormulaRender, ARenderThatIsNotLiveWaitsForTheTable) {
    const auto text = freshLongFormula();
    AudioEngine engine(AudioEngine::HostMode::Hosted);
    auto node = engine.getGraph().addNode(std::make_unique<WavetableOscillatorModule>());
    auto& wavetable = *dynamic_cast<WavetableOscillatorModule*>(node->getProcessor());
    setChoice(wavetable, "table", WavetableOscillatorModule::kLoadedTableChoice);
    wavetable.setExtraState(stateWithFormula(text));
    ASSERT_NE(wavetable.getWavetableName(), text);
    synth::OfflineTransportDriver driver(engine, 48000.0, 512, 2);
    EXPECT_EQ(wavetable.getWavetableName(), text);
}
