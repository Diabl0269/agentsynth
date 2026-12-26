// WavetableOscillatorModuleFormulaTests.cpp
// A formula as the loaded table: its frames, its place beside a loaded file, and its round trip through the binary
// state, the graph JSON and the state an undo replays.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "WavetableOscillatorModuleTestFixture.h"

namespace {

synth::shapes::ShapeFormula formulaOf(const juce::String& text) {
    const auto parsed = synth::shapes::ShapeFormula::parse(text, synth::shapes::ShapeFormula::Variables::xAndW);
    EXPECT_TRUE(parsed.formula.has_value()) << text << ": " << parsed.problem;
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

float peakOf(const std::vector<float>& v) {
    float peak = 0.0f;
    for (const float x : v)
        peak = std::max(peak, std::abs(x));
    return peak;
}

} // namespace

TEST_F(WavetableOscillatorModuleTest, AFormulaBecomesTheWave) {
    playFormula(*module, "sin(pi*x)");
    EXPECT_EQ(module->getNumFrames(), 1) << "no w: one frame";
    const auto wave = frameAt(*module, 0.0f);
    const float peak = peakOf(wave);
    ASSERT_GT(peak, 0.1f);
    for (size_t i = 0; i < wave.size(); ++i) {
        const double x = -1.0 + 2.0 * (double)i / (double)wave.size();
        EXPECT_NEAR(wave[i] / peak, std::sin(juce::MathConstants<double>::pi * x), 0.03) << i;
    }
    EXPECT_GT(rms(render(*module, 13, 4), 0), 0.05f);
}

TEST_F(WavetableOscillatorModuleTest, WMorphsTheFramesAcrossTheTable) {
    playFormula(*module, "sin(pi*x)*(1-w)+sin(2*pi*x)*w");
    EXPECT_EQ(module->getNumFrames(), WavetableOscillatorModule::kBuiltInFrames);
    const auto signChanges = [](const std::vector<float>& v) {
        int changes = 0;
        for (size_t i = 1; i < v.size(); ++i)
            changes += (v[i - 1] > 0.001f && v[i] <= 0.001f) || (v[i - 1] < -0.001f && v[i] >= -0.001f) ? 1 : 0;
        return changes;
    };
    EXPECT_GT(signChanges(frameAt(*module, 1.0f)), signChanges(frameAt(*module, 0.0f)))
        << "the octave plays at the end of the table";
}

TEST_F(WavetableOscillatorModuleTest, AConstantOrBadFormulaIsSilentNeverNonFinite) {
    for (const char* text : {"0.5", "0", "log(-1)", "1/0"}) {
        playFormula(*module, text);
        const auto out = render(*module, 13, 4);
        for (int i = 0; i < out.getNumSamples(); ++i)
            ASSERT_TRUE(std::isfinite(out.getSample(0, i))) << text;
        EXPECT_LT(peakOf(frameAt(*module, 0.0f)), 1.0e-3f) << text;
    }
}

TEST_F(WavetableOscillatorModuleTest, AFormulaAndAFileReplaceEachOther) {
    const auto file = writeWavetableFile("agentsynth_wt_formula.wav", 6);
    ASSERT_TRUE(module->loadWavetableFile(file));
    playFormula(*module, "x");
    EXPECT_EQ(module->getWavetableFile(), juce::File());
    EXPECT_EQ(module->getFormulaText(), "x");
    EXPECT_FALSE(module->getExtraState().getDynamicObject()->hasProperty("wavetableFile"));

    ASSERT_TRUE(module->loadWavetableFile(file));
    EXPECT_TRUE(module->getFormulaText().isEmpty());
    EXPECT_FALSE(module->getExtraState().getDynamicObject()->hasProperty("wavetableFormula"));
    EXPECT_EQ(module->getNumFrames(), 6);

    playFormula(*module, "x");
    EXPECT_FALSE(module->loadWavetableFile(file.getSiblingFile("not-there.wav")));
    EXPECT_EQ(module->getFormulaText(), "x") << "a file that does not load changes nothing";
    file.deleteFile();
}

TEST_F(WavetableOscillatorModuleTest, TheFormulaSurvivesTheBinaryStateAndTheGraphJson) {
    playFormula(*module, "sin(pi*x*(1+4*w))");
    const auto wave = frameAt(*module, 0.5f);

    juce::MemoryBlock state;
    module->getStateInformation(state);
    WavetableOscillatorModule viaBinary;
    viaBinary.setStateInformation(state.getData(), (int)state.getSize());
    EXPECT_EQ(viaBinary.getFormulaText(), "sin(pi*x*(1+4*w))");
    EXPECT_EQ(frameAt(viaBinary, 0.5f), wave);

    juce::AudioProcessorGraph source, restored;
    auto node = source.addNode(std::make_unique<WavetableOscillatorModule>());
    playFormula(*dynamic_cast<WavetableOscillatorModule*>(node->getProcessor()), "sin(pi*x*(1+4*w))");
    const auto json = juce::JSON::parse(juce::JSON::toString(synth::AIStateMapper::graphToJSON(source)));
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, restored, /*clearExisting=*/true, /*trusted=*/true));
    auto* viaJson = dynamic_cast<WavetableOscillatorModule*>(restored.getNodes()[0]->getProcessor());
    ASSERT_NE(viaJson, nullptr);
    EXPECT_EQ(viaJson->getFormulaText(), "sin(pi*x*(1+4*w))");
    EXPECT_EQ(frameAt(*viaJson, 0.5f), wave);
}

// What an undo replays: the state from before the first formula is void, the one from before a second is a file's.
TEST_F(WavetableOscillatorModuleTest, AStateWithoutAFormulaTakesItAway) {
    const auto before = module->getExtraState();
    EXPECT_TRUE(before.isVoid());
    playFormula(*module, "x");
    render(*module, 13, 1); // the audio thread holds the formula's table
    module->setExtraState(before);
    EXPECT_TRUE(module->getFormulaText().isEmpty());
    EXPECT_FALSE(module->hasLoadedWavetable());
    EXPECT_TRUE(module->getExtraState().isVoid());

    // "Loaded File" with nothing loaded sounds as the first built-in table, on the audio thread too.
    module->prepareToPlay(kSampleRate, kBlockSize);
    render(*module, 13, 2);
    module->prepareToPlay(kSampleRate, kBlockSize);
    const auto after = render(*module, 13, 4);
    WavetableOscillatorModule fresh;
    setChoice(fresh, "table", WavetableOscillatorModule::kLoadedTableChoice);
    fresh.prepareToPlay(kSampleRate, kBlockSize);
    const auto expected = render(fresh, 13, 4);
    EXPECT_NEAR(rms(after, 0), rms(expected, 0), 0.01f);

    const auto file = writeWavetableFile("agentsynth_wt_formula_undo.wav", 6);
    ASSERT_TRUE(module->loadWavetableFile(file));
    const auto withFile = module->getExtraState();
    playFormula(*module, "x");
    const auto withFormula = module->getExtraState();
    module->setExtraState(withFile);
    EXPECT_EQ(module->getWavetableFile(), file);
    EXPECT_EQ(module->getNumFrames(), 6);
    module->setExtraState(withFormula);
    EXPECT_EQ(module->getFormulaText(), "x");
    EXPECT_EQ(module->getWavetableFile(), juce::File());
    file.deleteFile();
}

TEST_F(WavetableOscillatorModuleTest, ASavedFormulaThatDoesNotReadIsDropped) {
    juce::DynamicObject::Ptr state = new juce::DynamicObject();
    state->setProperty("wavetableFormula", "sin(pi*x");
    module->setExtraState(juce::var(state.get()));
    EXPECT_FALSE(module->hasLoadedWavetable());
    EXPECT_TRUE(module->getExtraState().isVoid());
}

TEST_F(WavetableOscillatorModuleTest, AModelPatchCannotSetAFormula) {
    const auto json = juce::JSON::parse(
        R"({"nodes":[{"id":1,"type":"Wavetable","state":{"wavetableFormula":"x"}}],"connections":[]})");
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, graph, /*clearExisting=*/true, /*trusted=*/false));
    auto* authored = dynamic_cast<WavetableOscillatorModule*>(graph.getNodes()[0]->getProcessor());
    ASSERT_NE(authored, nullptr);
    EXPECT_TRUE(authored->getFormulaText().isEmpty()) << "a node's state applies on the trusted path only";
}
