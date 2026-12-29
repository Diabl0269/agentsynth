// WavetableOscillatorModuleDrawnTests.cpp
// A wavetable drawn by hand: its frames, harmonics and Tidy up, the sketch the box edits, and its place in the module
// beside a file and a formula, saved with the project and safe against a malformed state.

#include "AI/AIStateMapper/AIStateMapper.h"
#include "Modules/WavetableOscillatorModule/TableSketch.h"
#include "WavetableOscillatorModuleTestFixture.h"

using synth::LfoCustomWave;
using wavetable::Cycle;
using wavetable::DrawnFrame;
using wavetable::DrawnTable;
using wavetable::TableSketch;
using wavetable::Tidy;

namespace {

LfoCustomWave dip() {
    LfoCustomWave wave;
    wave.points = {{0, 1, 0}, {0.5f, 0, 0}, {1, 1, 0}};
    return wave;
}

DrawnTable fourKinds() {
    DrawnTable table;
    table.frames = {DrawnFrame::fromWave(dip()), DrawnFrame::fromFormula("sin(pi*x)"), DrawnFrame::fromBuiltIn(1, 3),
                    DrawnFrame::fromCycle(DrawnFrame::fromFormula("x")->cycle())};
    return table;
}

float worstBetween(const Cycle& a, const Cycle& b) {
    float worst = a.size() == b.size() ? 0.0f : 99.0f;
    for (size_t i = 0; i < std::min(a.size(), b.size()); ++i)
        worst = std::max(worst, std::abs(a[i] - b[i]));
    return worst;
}

float highest(const Cycle& c) { return *std::max_element(c.begin(), c.end()); }
float lowest(const Cycle& c) { return *std::min_element(c.begin(), c.end()); }

std::vector<float> frameAt(WavetableOscillatorModule& module, float position) {
    std::vector<float> out;
    module.getDisplayWaveformAt(out, 256, position);
    return out;
}

} // namespace

TEST(DrawnTable, EveryKindOfFrameComesBackFromTheSavedForm) {
    auto table = fourKinds();
    table.between = DrawnTable::Between::harmonics;
    const auto back = DrawnTable::fromVar(juce::JSON::parse(juce::JSON::toString(table.toVar())));
    ASSERT_TRUE(back.has_value());
    EXPECT_TRUE(*back == table);
    for (size_t i = 0; i < table.frames.size(); ++i)
        EXPECT_LT(worstBetween(back->frames[i]->cycle(), table.frames[i]->cycle()), 1e-4f) << i;
}

TEST(DrawnTable, ASavedFormThatIsNotAWholeTableReadsAsNone) {
    for (const char* text : {"null", "3", "[]", "{}", R"({"frames":[]})", R"({"frames":[3]})", R"({"frames":[{}]})",
                             R"({"version":1,"frames":[{"formula":"sin("}]})"})
        EXPECT_FALSE(DrawnTable::fromVar(juce::JSON::parse(text)).has_value()) << text;

    auto tooMany = juce::JSON::parse(juce::JSON::toString(fourKinds().toVar()));
    auto* frames = tooMany.getDynamicObject()->getProperty("frames").getArray();
    ASSERT_NE(frames, nullptr);
    while (frames->size() <= DrawnTable::kMaxFrames)
        frames->add(juce::var(frames->getReference(0)));
    EXPECT_FALSE(DrawnTable::fromVar(tooMany).has_value());
}

TEST(DrawnTable, ALongTableIsSpreadOverTheFramesItMayHave) {
    const auto formula = synth::shapes::ShapeFormula::parse("x*w", synth::shapes::ShapeFormula::Variables::xAndW);
    WavetableOscillatorModule module;
    module.setFormula(*formula.formula);
    setChoice(module, "table", WavetableOscillatorModule::kLoadedTableChoice);
    const auto frames = module.framesToDrawOn();
    EXPECT_GE(frames.frames.size(), 2u);
    EXPECT_LE((int)frames.frames.size(), DrawnTable::kMaxFrames);
    EXPECT_LT(highest(frames.frames.front()->cycle()), highest(frames.frames.back()->cycle()));
}

TEST(DrawnTable, OneHarmonicChangesAndTheOthersStay) {
    const auto cycle = DrawnFrame::fromFormula("0.5*sin(pi*x)+0.2*sin(3*pi*x)")->cycle();
    const auto before = wavetable::harmonicsOf(cycle);
    ASSERT_EQ((int)before.size(), wavetable::kShownHarmonics);
    EXPECT_NEAR(before[0].level, 0.5f, 0.01f);
    EXPECT_NEAR(before[1].level, 0.0f, 0.01f);
    EXPECT_NEAR(before[2].level, 0.2f, 0.01f);
    const auto after = wavetable::harmonicsOf(wavetable::withHarmonics(cycle, {{4, {0.1f, 1.0f}}}));
    EXPECT_NEAR(after[4].level, 0.1f, 0.01f);
    EXPECT_NEAR(after[4].phase, 1.0f, 0.03f);
    for (const size_t i : {0u, 1u, 2u, 3u, 5u})
        EXPECT_NEAR(after[i].level, before[i].level, 0.01f) << i;
}

TEST(DrawnTable, TidyDoesWhatEachNameSays) {
    const auto small = DrawnFrame::fromFormula("0.3*x+0.2");
    const auto full = wavetable::tidied(small, Tidy::fullHeight)->cycle();
    EXPECT_NEAR(std::max(highest(full), -lowest(full)), 1.0f, 0.02f);
    const auto centred = wavetable::tidied(small, Tidy::centre)->cycle();
    EXPECT_NEAR(highest(centred), -lowest(centred), 0.01f);
    const auto joined = wavetable::tidied(small, Tidy::joinEnds)->cycle();
    EXPECT_NEAR(joined.front(), joined.back(), 0.02f);
    const auto cycle = small->cycle();
    const auto flipped = wavetable::tidied(small, Tidy::flip)->cycle();
    const auto reversed = wavetable::tidied(small, Tidy::reverse)->cycle();
    const size_t at = cycle.size() / 5;
    EXPECT_NEAR(flipped[at], -cycle[at], 0.01f);
    EXPECT_NEAR(reversed[at], cycle[cycle.size() - 1 - at], 0.01f);
}

TEST(TableSketch, AFormulaWithoutWMakesTheTableInTheSmallBoxAndOneFrameInTheBigOne) {
    TableSketch small(fourKinds(), 1, {});
    EXPECT_EQ(small.shape().getText(), "sin(pi*x)");
    small.type("x");
    ASSERT_TRUE(small.wholeFormula().has_value());
    EXPECT_EQ(small.numFrames(), 1);

    TableSketch big(fourKinds(), 1, {});
    big.showFrames();
    big.type("x");
    EXPECT_FALSE(big.wholeFormula().has_value());
    EXPECT_EQ(big.numFrames(), 4);
    EXPECT_TRUE(*big.table().frames[1] == *DrawnFrame::fromFormula("x"));
    EXPECT_TRUE(*big.table().frames[0] == *fourKinds().frames[0]);
    big.type("x*w");
    EXPECT_TRUE(big.wholeFormula().has_value()) << "w is the place in the table, so it makes all of it";
}

TEST(TableSketch, FramesAreAddedMovedAndTakenAway) {
    TableSketch sketch(fourKinds(), 0, {});
    sketch.showFrames();
    EXPECT_TRUE(sketch.duplicateFrame());
    EXPECT_EQ(sketch.numFrames(), 5);
    EXPECT_EQ(sketch.frame(), 1);
    sketch.type("x^3");
    EXPECT_TRUE(sketch.moveFrame(1));
    EXPECT_EQ(sketch.frame(), 2);
    EXPECT_EQ(sketch.shape().getText(), "x^3") << "the moved frame stays on show";
    EXPECT_TRUE(sketch.removeFrame());
    EXPECT_EQ(sketch.numFrames(), 4);
    while (sketch.duplicateFrame())
        ASSERT_LE(sketch.numFrames(), DrawnTable::kMaxFrames);
    EXPECT_EQ(sketch.numFrames(), DrawnTable::kMaxFrames);
    while (sketch.removeFrame())
        ASSERT_GE(sketch.numFrames(), 1);
    EXPECT_EQ(sketch.numFrames(), 1) << "the last one stays";
}

TEST(TableSketch, WithAllFramesOnAnEditReachesEachOfThem) {
    TableSketch sketch(fourKinds(), 1, {});
    sketch.showFrames();
    sketch.setChangesAll(true);
    const auto before = fourKinds();
    sketch.tidy(Tidy::flip);
    for (size_t i = 0; i < before.frames.size(); ++i) {
        const auto was = before.frames[i]->cycle();
        const auto now = sketch.table().frames[i]->cycle();
        EXPECT_NEAR(now[was.size() / 5], -was[was.size() / 5], 0.02f) << i;
    }
    sketch.setHarmonics({{9, {0.3f, 0.0f}}});
    for (const auto& frame : sketch.table().frames)
        EXPECT_GT(wavetable::harmonicsOf(frame->cycle())[9].level, 0.1f);
}

TEST(TableSketch, DrawingOnAFormulasTableMakesItFrames) {
    DrawnTable one;
    one.frames = {DrawnFrame::fromFormula("x")};
    TableSketch sketch(one, 0, "sin(pi*x)*(1-w)+x*w");
    ASSERT_TRUE(sketch.wholeFormula().has_value());
    const int frames = sketch.numFrames();
    EXPECT_GT(frames, 1);
    sketch.select(frames - 1);
    sketch.draw(dip());
    EXPECT_FALSE(sketch.wholeFormula().has_value());
    EXPECT_EQ(sketch.numFrames(), frames);
    EXPECT_LT(worstBetween(sketch.table().frames.back()->cycle(), DrawnFrame::fromWave(dip())->cycle()), 1e-3f);
}

TEST_F(WavetableOscillatorModuleTest, ADrawnTablePlaysAndMorphsThroughItsFrames) {
    module->setDrawnTable(fourKinds());
    setChoice(*module, "table", WavetableOscillatorModule::kLoadedTableChoice);
    EXPECT_EQ(module->getNumFrames(), 4);
    EXPECT_GT(rms(render(*module, 13, 6), 0), 0.02f);
    EXPECT_NE(frameAt(*module, 0.0f), frameAt(*module, 1.0f));
    ASSERT_NE(module->getDrawnTable(), nullptr);
    EXPECT_TRUE(module->framesToDrawOn() == fourKinds()) << "the box opens on what plays";
}

TEST_F(WavetableOscillatorModuleTest, ADrawnTableAFileAndAFormulaReplaceEachOther) {
    const auto formula = synth::shapes::ShapeFormula::parse("x");
    module->setFormula(*formula.formula);
    module->setDrawnTable(fourKinds());
    EXPECT_TRUE(module->getFormulaText().isEmpty());
    const auto file = writeWavetableFile("agentsynth_wt_drawn.wav", 6);
    ASSERT_TRUE(module->loadWavetableFile(file));
    EXPECT_EQ(module->getDrawnTable(), nullptr);
    module->setDrawnTable(fourKinds());
    EXPECT_EQ(module->getWavetableFile(), juce::File());
    module->setFormula(*formula.formula);
    EXPECT_EQ(module->getDrawnTable(), nullptr);
    file.deleteFile();
}

TEST_F(WavetableOscillatorModuleTest, ADrawnTableSurvivesTheBinaryStateTheGraphJsonAndAnUndo) {
    const auto before = module->getExtraState();
    module->setDrawnTable(fourKinds());
    setChoice(*module, "table", WavetableOscillatorModule::kLoadedTableChoice);
    const auto wave = frameAt(*module, 0.0f);
    const auto drawn = module->getExtraState();

    juce::MemoryBlock state;
    module->getStateInformation(state);
    WavetableOscillatorModule viaBinary;
    viaBinary.setStateInformation(state.getData(), (int)state.getSize());
    ASSERT_NE(viaBinary.getDrawnTable(), nullptr);
    EXPECT_TRUE(*viaBinary.getDrawnTable() == fourKinds());
    EXPECT_EQ(frameAt(viaBinary, 0.0f), wave);

    juce::AudioProcessorGraph source, restored;
    auto node = source.addNode(std::make_unique<WavetableOscillatorModule>());
    dynamic_cast<WavetableOscillatorModule*>(node->getProcessor())->setDrawnTable(fourKinds());
    const auto json = juce::JSON::parse(juce::JSON::toString(synth::AIStateMapper::graphToJSON(source)));
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(json, restored, /*clearExisting=*/true, /*trusted=*/true));
    auto* viaJson = dynamic_cast<WavetableOscillatorModule*>(restored.getNodes()[0]->getProcessor());
    ASSERT_NE(viaJson, nullptr);
    ASSERT_NE(viaJson->getDrawnTable(), nullptr);
    EXPECT_TRUE(*viaJson->getDrawnTable() == fourKinds());

    module->setExtraState(before);
    EXPECT_EQ(module->getDrawnTable(), nullptr) << "an undo takes it away";
    module->setExtraState(drawn);
    ASSERT_NE(module->getDrawnTable(), nullptr) << "and a redo brings it back";
    EXPECT_EQ(frameAt(*module, 0.0f), wave);
}

TEST_F(WavetableOscillatorModuleTest, AModelPatchCannotSetADrawnTable) {
    module->setDrawnTable(fourKinds());
    juce::DynamicObject::Ptr entry = new juce::DynamicObject();
    entry->setProperty("id", 1);
    entry->setProperty("type", "Wavetable");
    entry->setProperty("state", module->getExtraState());
    juce::DynamicObject::Ptr patch = new juce::DynamicObject();
    patch->setProperty("nodes", juce::Array<juce::var>{juce::var(entry.get())});
    patch->setProperty("connections", juce::Array<juce::var>{});
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(synth::AIStateMapper::applyJSONToGraph(juce::var(patch.get()), graph, true, /*trusted=*/false));
    auto* authored = dynamic_cast<WavetableOscillatorModule*>(graph.getNodes()[0]->getProcessor());
    ASSERT_NE(authored, nullptr);
    EXPECT_EQ(authored->getDrawnTable(), nullptr);
}

TEST(DrawnTable, TheModelIsToldOfADrawnTableNotSentItsFrames) {
    juce::AudioProcessorGraph graph;
    auto node = graph.addNode(std::make_unique<WavetableOscillatorModule>());
    auto& drawn = *dynamic_cast<WavetableOscillatorModule*>(node->getProcessor());
    drawn.setDrawnTable(fourKinds());
    const auto told = juce::JSON::toString(synth::AIStateMapper::graphToJSON(graph, /*forModel=*/true));
    EXPECT_TRUE(told.contains("drawn by hand, 4 frames"));
    ASSERT_NE(drawn.getDrawnTable(), nullptr);
    EXPECT_TRUE(*drawn.getDrawnTable() == fourKinds()) << "the module keeps its own";
}
