// Morph3DTests.cpp -- the morph map's third direction on the Filter's Custom type and the LFO's Custom wave: with 3D
// off the sound is the flat map's whatever depths and Morph Z cables are stored, with 3D on depth moves the blend,
// depths survive save/load, per-note cursors glide in depth, and cables saved on the old CV channels stay put.
#include "AI/AIStateMapper/AIStateMapper.h"
#include "Filter/CustomFilterTestHelpers.h"
#include "Modules/Filter/CustomFilterBlend.h"
#include "Modules/Filter/CustomFilterShapes.h"
#include "Modules/FilterModule.h"
#include "Modules/LFOModule.h"
#include "Modules/Shapes/MorphShapes.h"
#include <algorithm>
#include <cmath>
#include <gtest/gtest.h>

using namespace synth;
using namespace synth::test;

namespace {

constexpr int kBlock = 512;

juce::RangedAudioParameter* findParam(juce::AudioProcessor& m, const juce::String& id) {
    for (auto* p : m.getParameters())
        if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p); r != nullptr && r->paramID == id)
            return r;
    return nullptr;
}

void setPlain(juce::AudioProcessor& m, const juce::String& id, float plain) {
    auto* p = findParam(m, id);
    ASSERT_NE(p, nullptr) << id;
    p->setValueNotifyingHost(p->convertTo0to1(plain));
}

/** Two low passes and a high pass, each with its own depth; `keepDepth` false drops the third value. */
CustomFilterShapes filterShapes(bool keepDepth) {
    CustomFilterShapes s;
    s.shapes = {
        makeShape("a", {{20.0f, 0.0f}, {300.0f, 0.0f}, {3000.0f, -30.0f}, {20000.0f, -40.0f}}, {0.2f, 0.3f, 0.0f}),
        makeShape("b", {{20.0f, -40.0f}, {500.0f, -30.0f}, {5000.0f, 0.0f}, {20000.0f, 0.0f}}, {0.8f, 0.3f, 1.0f}),
        makeShape("c", {{20.0f, -20.0f}, {1000.0f, 0.0f}, {20000.0f, -20.0f}}, {0.5f, 0.8f, 0.8f})};
    if (!keepDepth)
        for (auto& shape : s.shapes)
            shape.position.resize(2);
    return s;
}

LfoCustomShapes lfoShapes(bool keepDepth) {
    LfoCustomShapes s;
    s.shapes.push_back({"up", LfoCustomWave::preset(LfoCustomWave::Preset::RampUp), {0.5f, 0.5f, 0.0f}});
    s.shapes.push_back({"down", LfoCustomWave::preset(LfoCustomWave::Preset::RampDown), {0.5f, 0.5f, 1.0f}});
    if (!keepDepth)
        for (auto& shape : s.shapes)
            shape.position.resize(2);
    return s;
}

/** Noise through a Custom filter, Audio L, with a pitch on Pitch and `zCv` on the Morph Z CV channel. */
std::vector<float> renderFilter(FilterModule& m, int blocks, float zCv) {
    juce::AudioBuffer<float> buf(FilterModule::kNumChannels, kBlock);
    juce::MidiBuffer midi;
    juce::Random rng(99);
    std::vector<float> out;
    for (int b = 0; b < blocks; ++b) {
        buf.clear();
        for (int i = 0; i < kBlock; ++i) {
            buf.setSample(0, i, rng.nextFloat() - 0.5f);
            buf.setSample(FilterModule::kPitchBase, i, 220.0f);
            buf.setSample(FilterModule::kMorphZCVChannel, i, zCv);
        }
        m.processBlock(buf, midi);
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + kBlock);
    }
    return out;
}

std::unique_ptr<FilterModule> makeFilter(bool keepDepth, bool threeD, float z,
                                         CustomFilterPerNote::Mode mode = CustomFilterPerNote::Mode::Off) {
    auto m = std::make_unique<FilterModule>();
    setPlain(*m, "filterType", (float)FilterModule::kCustomTypeIndex);
    setPlain(*m, "morphX", 0.3f);
    setPlain(*m, "morphZ", z);
    setPlain(*m, "morph3d", threeD ? 1.0f : 0.0f);
    m->setCustomShapes(filterShapes(keepDepth));
    CustomFilterPerNote p;
    p.mode = mode;
    p.smoothness = 0.0f;
    m->setCustomPerNote(p);
    m->prepareToPlay(kTestSampleRate, kBlock);
    return m;
}

std::vector<float> renderLfo(bool keepDepth, bool threeD, float z, float zCv) {
    LFOModule lfo;
    lfo.prepareToPlay(kTestSampleRate, kBlock);
    setPlain(lfo, "shape", (float)LFOModule::kCustomShapeIndex);
    setPlain(lfo, "mode", 0.0f);
    setPlain(lfo, "rateHz", 5.0f);
    setPlain(lfo, "morphZ", z);
    setPlain(lfo, "morph3d", threeD ? 1.0f : 0.0f);
    lfo.setCustomShapes(lfoShapes(keepDepth));
    std::vector<float> out;
    for (int b = 0; b < 8; ++b) {
        juce::AudioBuffer<float> buf(LFOModule::kNumInputs, kBlock);
        buf.clear();
        for (int i = 0; i < kBlock; ++i)
            buf.setSample(LFOModule::kMorphZChannel, i, zCv);
        juce::MidiBuffer midi;
        lfo.processBlock(buf, midi);
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + kBlock);
    }
    return out;
}

float largestDifference(const std::vector<float>& a, const std::vector<float>& b) {
    float m = 0.0f;
    for (size_t i = 0; i < a.size(); ++i)
        m = std::max(m, std::abs(a[i] - b[i]));
    return m;
}

} // namespace

TEST(Morph3D, TheThirdDirectionWeighsAShapeByItsDepth) {
    const float xs[] = {0.5f, 0.5f}, ys[] = {0.5f, 0.5f}, zs[] = {0.0f, 1.0f};
    float w[2] = {};
    morph::blendWeights3D(xs, ys, zs, 2, 0.5f, 0.5f, 0.0f, w);
    EXPECT_GT(w[0], 0.999f);
    morph::blendWeights3D(xs, ys, zs, 2, 0.5f, 0.5f, 1.0f, w);
    EXPECT_GT(w[1], 0.999f);
    morph::blendWeights3D(xs, ys, zs, 2, 0.5f, 0.5f, 0.5f, w);
    EXPECT_FLOAT_EQ(w[0], 0.5f);
    morph::blendWeights(xs, ys, 2, 0.5f, 0.5f, w);
    EXPECT_FLOAT_EQ(w[0], 0.5f) << "flat: depth does not exist";
}

TEST(Morph3D, AnLfoWith3DOffSoundsAsTheFlatMapDespiteDepthsAndALiveMorphZCable) {
    const auto flat = renderLfo(false, false, 0.5f, 0.0f);
    EXPECT_EQ(renderLfo(true, false, 0.9f, 0.4f), flat);
    EXPECT_GT(largestDifference(renderLfo(true, true, 1.0f, 0.0f), flat), 0.3f) << "3D on: depth moves the wave";
    EXPECT_GT(largestDifference(renderLfo(true, true, 0.0f, 1.0f), renderLfo(true, true, 0.0f, 0.0f)), 0.3f)
        << "3D on: the Morph Z cable moves the wave";
}

TEST(Morph3D, AFilterWith3DOffSoundsAsTheFlatMapDespiteDepthsAndALiveMorphZCable) {
    for (const auto mode : {CustomFilterPerNote::Mode::Off, CustomFilterPerNote::Mode::ByPitch}) {
        auto plain = makeFilter(false, false, 0.5f, mode);
        const auto flat = renderFilter(*plain, 8, 0.0f);
        auto stored = makeFilter(true, false, 0.9f, mode);
        EXPECT_EQ(renderFilter(*stored, 8, 0.4f), flat) << (int)mode;
        auto deep = makeFilter(true, true, 1.0f, mode);
        EXPECT_GT(largestDifference(renderFilter(*deep, 8, 0.0f), flat), 0.02f) << (int)mode;
    }
}

TEST(Morph3D, TurningTheSwitchOnRedesignsAHeldFilter) {
    auto switched = makeFilter(true, false, 1.0f);
    renderFilter(*switched, 4, 0.0f);
    auto reference = makeFilter(true, false, 1.0f);
    renderFilter(*reference, 4, 0.0f);
    setPlain(*switched, "morph3d", 1.0f);
    EXPECT_GT(largestDifference(renderFilter(*switched, 4, 0.0f), renderFilter(*reference, 4, 0.0f)), 0.02f);
}

TEST(Morph3D, TheDisplayedResponseUsesDepthOnlyWhenItIsGiven) {
    const auto flat = customfilter::blendedGridDb(filterShapes(true), 0.3f, 0.5f);
    EXPECT_EQ(flat, customfilter::blendedGridDb(filterShapes(false), 0.3f, 0.5f));
    EXPECT_NE(customfilter::blendedGridDb(filterShapes(true), 0.3f, 0.5f, 1.0f), flat);
}

TEST(Morph3D, DepthsSurviveSaveAndLoadAndAFlatShapeStaysFlat) {
    auto source = makeFilter(true, true, 0.25f);
    FilterModule loaded;
    loaded.setExtraState(source->getExtraState());
    const auto& shapes = loaded.getCustomShapes().shapes;
    ASSERT_EQ(shapes.size(), 3u);
    ASSERT_EQ(shapes[1].position.size(), 3u);
    EXPECT_FLOAT_EQ(shapes[1].position[2], 1.0f);

    auto flat = makeFilter(false, false, 0.5f);
    FilterModule loadedFlat;
    loadedFlat.setExtraState(flat->getExtraState());
    for (const auto& shape : loadedFlat.getCustomShapes().shapes) {
        EXPECT_EQ(shape.position.size(), 2u) << "no depth is invented";
        EXPECT_FLOAT_EQ(morph::depthOf(shape.position), 0.5f);
    }

    LFOModule lfo, lfoLoaded;
    LfoCustomShapes one = lfoShapes(true);
    one.shapes.resize(1);
    one.shapes[0].name = {};
    one.shapes[0].position = {0.5f, 0.5f, 0.8f};
    lfo.setCustomShapes(one);
    lfoLoaded.setExtraState(lfo.getExtraState());
    EXPECT_FLOAT_EQ(morph::depthOf(lfoLoaded.getCustomShapes().shapes[0].position), 0.8f)
        << "a single centred shape with a depth is not the plain wave";
}

TEST(Morph3D, APerNoteCursorTakesItsShapesDepthAndAShapelessNoteTheRings) {
    CustomFilterVoiceCursors cursors;
    cursors.prepare(kTestSampleRate);
    const float x[] = {0.1f, 0.9f}, y[] = {0.5f, 0.5f}, z[] = {0.0f, 1.0f};
    const int order[] = {0, 1};
    const CustomFilterVoiceCursors::ShapeMap map{2, x, y, order, z};
    CustomFilterVoiceCursors::Settings settings;
    settings.mode = CustomFilterPerNote::Mode::ByPitch;
    const CustomFilterVoiceCursors::VoiceInput high{2000.0f, 2000.0f, true};
    cursors.update(&high, 1, kBlock, settings, map, 0.5f, 0.5f, 0.3f);
    EXPECT_FLOAT_EQ(cursors.getZ(0), 1.0f);

    settings.mode = CustomFilterPerNote::Mode::ByHand; // no key map: the note has no shape
    const CustomFilterVoiceCursors::VoiceInput low{110.0f, 110.0f, true};
    cursors.update(&low, 1, kBlock, settings, map, 0.5f, 0.5f, 0.3f);
    EXPECT_FLOAT_EQ(cursors.getZ(0), 0.3f);
}

TEST(Morph3D, MorphZIsAKnobOnlyTargetOnBothModulesAndTheDisplayValueFollowsItsCable) {
    FilterModule filter;
    LFOModule lfo;
    for (juce::AudioProcessor* module :
         {static_cast<juce::AudioProcessor*>(&filter), static_cast<juce::AudioProcessor*>(&lfo)}) {
        auto* z = findParam(*module, "morphZ");
        ASSERT_NE(z, nullptr);
        EXPECT_FLOAT_EQ(z->convertFrom0to1(z->getValue()), 0.5f);
        auto* on = dynamic_cast<juce::AudioParameterBool*>(findParam(*module, "morph3d"));
        ASSERT_NE(on, nullptr);
        EXPECT_FALSE(on->get());
    }
    const auto zTarget = [](const std::vector<ModulationTarget>& targets) {
        for (const auto& t : targets)
            if (t.paramId == "morphZ")
                return std::pair<int, bool>{t.channelIndex, t.knobOnly};
        return std::pair<int, bool>{-1, false};
    };
    EXPECT_EQ(zTarget(filter.getModulationTargets()), (std::pair<int, bool>{35, true}));
    EXPECT_EQ(zTarget(lfo.getModulationTargets()), (std::pair<int, bool>{7, true}));

    auto playing = makeFilter(true, true, 0.25f);
    renderFilter(*playing, 1, 0.5f);
    EXPECT_FLOAT_EQ(playing->getCurrentMorphZ(), 0.25f);
    EXPECT_FLOAT_EQ(playing->getModulatedMorphZ(), 0.75f);
}

// A project saved before Morph Z existed: its cables into the Filter's and the LFO's CV inputs load on the same
// raw channels.
TEST(Morph3D, AnOlderProjectsCvCablesKeepTheirChannels) {
    const auto patch = juce::JSON::parse(R"({"nodes": [
        {"id": 1, "type": "LFO"},
        {"id": 2, "type": "Filter", "params": {"filterType": "Custom"}},
        {"id": 3, "type": "LFO", "params": {"shape": "Custom"}}],
      "connections": [
        {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 28}, {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 29},
        {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 31}, {"src": 1, "srcPort": 0, "dst": 2, "dstPort": 34},
        {"src": 1, "srcPort": 0, "dst": 3, "dstPort": 5}, {"src": 1, "srcPort": 0, "dst": 3, "dstPort": 6}]})");
    juce::AudioProcessorGraph graph;
    ASSERT_TRUE(AIStateMapper::applyJSONToGraph(patch, graph, true, true));
    std::vector<int> filterPorts, lfoPorts;
    for (const auto& c : graph.getConnections()) {
        auto* dst = graph.getNodeForId(c.destination.nodeID);
        ASSERT_NE(dst, nullptr);
        // A CV cable runs through its own attenuverter: only the legs that end on the two modules count.
        if (dynamic_cast<FilterModule*>(dst->getProcessor()) != nullptr)
            filterPorts.push_back(c.destination.channelIndex);
        else if (dynamic_cast<LFOModule*>(dst->getProcessor()) != nullptr)
            lfoPorts.push_back(c.destination.channelIndex);
    }
    std::sort(filterPorts.begin(), filterPorts.end());
    std::sort(lfoPorts.begin(), lfoPorts.end());
    EXPECT_EQ(filterPorts, (std::vector<int>{28, 29, 31, 34}));
    EXPECT_EQ(lfoPorts, (std::vector<int>{5, 6}));
}
