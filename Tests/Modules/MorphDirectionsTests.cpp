// MorphDirectionsTests.cpp -- Morph 4, 5 and 6 on the Filter's Custom type and the LFO's Custom wave: a direction
// counts only while 3D and its switch are on and there are enough shapes; otherwise the sound is the 3D map's, sample
// for sample, whatever values and cables are stored.
#include "Filter/CustomFilterTestHelpers.h"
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

/** `count` shapes; shape i differs on the map's x and, for i == 4, on Morph 4. */
std::vector<float> placeOf(int i) {
    static const std::vector<std::vector<float>> places = {{0.1f, 0.2f, 0.2f, 0.5f},
                                                           {0.9f, 0.2f, 0.5f, 0.5f},
                                                           {0.5f, 0.9f, 0.8f, 0.5f},
                                                           {0.2f, 0.8f, 0.5f, 0.5f},
                                                           {0.5f, 0.5f, 0.5f, 1.0f}};
    return places[(size_t)i];
}

CustomFilterShapes filterShapes(int count) {
    CustomFilterShapes s;
    for (int i = 0; i < count; ++i) {
        const float db = -8.0f * (float)i;
        s.shapes.push_back(makeShape("s", {{20.0f, db}, {1000.0f, i == 4 ? 12.0f : db}, {20000.0f, db}}, placeOf(i)));
    }
    return s;
}

LfoCustomShapes lfoShapes(int count) {
    const LfoCustomWave::Preset presets[] = {LfoCustomWave::Preset::RampUp, LfoCustomWave::Preset::RampDown,
                                             LfoCustomWave::Preset::Triangle, LfoCustomWave::Preset::SoftSine,
                                             LfoCustomWave::Preset::Square};
    LfoCustomShapes s;
    for (int i = 0; i < count; ++i)
        s.shapes.push_back({"s", LfoCustomWave::preset(presets[i]), placeOf(i)});
    return s;
}

struct Setup {
    int shapes = 5;
    bool on = false;
    float morph4 = 0.5f;
    float cv = 0.0f; // on Morph 4's CV channel
    bool threeD = true;
};

std::vector<float> renderLfo(const Setup& s) {
    LFOModule lfo;
    lfo.prepareToPlay(kTestSampleRate, kBlock);
    setPlain(lfo, "shape", (float)LFOModule::kCustomShapeIndex);
    setPlain(lfo, "mode", 0.0f);
    setPlain(lfo, "rateHz", 5.0f);
    setPlain(lfo, "morph3d", s.threeD ? 1.0f : 0.0f);
    setPlain(lfo, "morph4d", s.on ? 1.0f : 0.0f);
    setPlain(lfo, "morph4", s.morph4);
    lfo.setCustomShapes(lfoShapes(s.shapes));
    std::vector<float> out;
    for (int b = 0; b < 8; ++b) {
        juce::AudioBuffer<float> buf(LFOModule::kNumInputs, kBlock);
        buf.clear();
        for (int i = 0; i < kBlock; ++i)
            buf.setSample(LFOModule::kMorph4Channel, i, s.cv);
        juce::MidiBuffer midi;
        lfo.processBlock(buf, midi);
        out.insert(out.end(), buf.getReadPointer(0), buf.getReadPointer(0) + kBlock);
    }
    return out;
}

std::vector<float> renderFilter(const Setup& s, CustomFilterPerNote::Mode mode) {
    FilterModule m;
    setPlain(m, "filterType", (float)FilterModule::kCustomTypeIndex);
    setPlain(m, "morphX", 0.5f);
    setPlain(m, "morph3d", s.threeD ? 1.0f : 0.0f);
    setPlain(m, "morph4d", s.on ? 1.0f : 0.0f);
    setPlain(m, "morph4", s.morph4);
    m.setCustomShapes(filterShapes(s.shapes));
    CustomFilterPerNote p;
    p.mode = mode;
    p.smoothness = 0.0f;
    m.setCustomPerNote(p);
    m.prepareToPlay(kTestSampleRate, kBlock);
    juce::AudioBuffer<float> buf(FilterModule::kNumChannels, kBlock);
    juce::MidiBuffer midi;
    juce::Random rng(99);
    std::vector<float> out;
    for (int b = 0; b < 8; ++b) {
        buf.clear();
        for (int i = 0; i < kBlock; ++i) {
            buf.setSample(0, i, rng.nextFloat() - 0.5f);
            buf.setSample(FilterModule::kPitchBase, i, 220.0f);
            buf.setSample(FilterModule::kMorph4CVChannel, i, s.cv);
        }
        m.processBlock(buf, midi);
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

TEST(MorphDirections, ADirectionCountsOnlyWithOneShapeMoreThanItsNumber) {
    EXPECT_EQ(morph::effectiveMask(0b111, 4), 0u);
    EXPECT_EQ(morph::effectiveMask(0b111, 5), 0b001u);
    EXPECT_EQ(morph::effectiveMask(0b111, 6), 0b011u);
    EXPECT_EQ(morph::effectiveMask(0b111, 7), 0b111u);
    EXPECT_EQ(morph::effectiveMask(0b100, 7), 0b100u) << "a lower direction need not be on";
}

TEST(MorphDirections, WithNoDirectionCountingTheWeightsAreExactlyTheFlatAnd3DOnes) {
    const float x[] = {0.1f, 0.7f, 0.4f}, y[] = {0.3f, 0.2f, 0.9f}, z[] = {0.0f, 1.0f, 0.6f};
    const float e[] = {0.0f, 1.0f, 0.2f};
    const morph::ShapeAxes axes{x, y, z, {e, e, e}};
    morph::ExtraCursor extra;
    extra.value = {0.9f, 0.1f, 0.3f};
    extra.mask = 0b111; // three shapes cannot fill any of them
    float a[3] = {}, b[3] = {};
    morph::blendWeightsAt(axes, 3, 0.33f, 0.61f, std::nullopt, extra, a);
    morph::blendWeights(x, y, 3, 0.33f, 0.61f, b);
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(a[i], b[i]);
    morph::blendWeightsAt(axes, 3, 0.33f, 0.61f, 0.2f, extra, a);
    morph::blendWeights3D(x, y, z, 3, 0.33f, 0.61f, 0.2f, b);
    for (int i = 0; i < 3; ++i)
        EXPECT_EQ(a[i], b[i]);
}

TEST(MorphDirections, TheNearestShapeFollowsACountingDirection) {
    auto shapes = lfoShapes(5).shapes;
    for (auto& s : shapes)
        s.position = {0.5f, 0.5f, 0.5f, 0.0f};
    shapes[4].position[3] = 1.0f;
    morph::ExtraCursor extra;
    extra.value = {1.0f, 0.5f, 0.5f};
    extra.mask = 1;
    EXPECT_EQ(morph::nearestShapeIndex(shapes, 0.5f, 0.5f, 0.5f, extra), 4);
    EXPECT_EQ(morph::nearestShapeIndex(shapes, 0.5f, 0.5f, std::nullopt, extra), 0) << "flat map";
}

TEST(MorphDirections, AnLfoDirectionThatDoesNotCountLeavesThe3DSoundAlone) {
    const auto five = renderLfo({5, false});
    EXPECT_EQ(renderLfo({5, false, 0.9f, 0.4f}), five) << "switched off";
    const auto four = renderLfo({4, false});
    EXPECT_EQ(renderLfo({4, true, 0.9f, 0.4f}), four) << "too few shapes: stored and cabled, no effect";
    const auto flat = renderLfo({5, false, 0.5f, 0.0f, false});
    EXPECT_EQ(renderLfo({5, true, 0.9f, 0.4f, false}), flat) << "3D off";
}

TEST(MorphDirections, AnLfoDirectionMovesTheWaveByKnobAndByCable) {
    const auto rest = renderLfo({5, true, 0.0f});
    EXPECT_GT(largestDifference(renderLfo({5, true, 1.0f}), rest), 0.2f);
    EXPECT_GT(largestDifference(renderLfo({5, true, 0.0f, 1.0f}), rest), 0.2f);
}

TEST(MorphDirections, AFilterDirectionCountsOnlyWhenItCanSharedAndPerNote) {
    for (const auto mode : {CustomFilterPerNote::Mode::Off, CustomFilterPerNote::Mode::ByHand}) {
        const auto four = renderFilter({4, false}, mode);
        EXPECT_EQ(renderFilter({4, true, 0.9f, 0.4f}, mode), four) << (int)mode;
        const auto rest = renderFilter({5, true, 0.0f}, mode);
        EXPECT_GT(largestDifference(renderFilter({5, true, 1.0f}, mode), rest), 0.02f) << (int)mode;
        EXPECT_GT(largestDifference(renderFilter({5, true, 0.0f, 1.0f}, mode), rest), 0.02f) << (int)mode;
    }
}

TEST(MorphDirections, APerNoteCursorTakesItsShapesPlaceOnEveryDirection) {
    CustomFilterVoiceCursors cursors;
    cursors.prepare(kTestSampleRate);
    const float x[] = {0.1f, 0.9f}, y[] = {0.5f, 0.5f}, z[] = {0.0f, 1.0f}, e[] = {0.25f, 0.75f};
    const int order[] = {0, 1};
    const CustomFilterVoiceCursors::ShapeMap map{2, x, y, order, z, {e, e, e}};
    CustomFilterVoiceCursors::Settings settings;
    settings.mode = CustomFilterPerNote::Mode::ByPitch;
    const CustomFilterVoiceCursors::VoiceInput high{2000.0f, 2000.0f, true};
    cursors.update(&high, 1, kBlock, settings, map, 0.5f, 0.5f, 0.5f, {0.1f, 0.1f, 0.1f});
    EXPECT_FLOAT_EQ(cursors.getExtra(0)[0], 0.75f);
    EXPECT_FLOAT_EQ(cursors.getExtra(0)[2], 0.75f);
}

TEST(MorphDirections, ParametersFollowThe3DSwitchOffByDefaultWithKnobOnlyTargets) {
    FilterModule filter;
    LFOModule lfo;
    for (juce::AudioProcessor* module :
         {static_cast<juce::AudioProcessor*>(&filter), static_cast<juce::AudioProcessor*>(&lfo)}) {
        juce::StringArray ids;
        for (auto* p : module->getParameters())
            if (auto* r = dynamic_cast<juce::RangedAudioParameter*>(p))
                ids.add(r->paramID);
        const int at = ids.indexOf("morph3d");
        ASSERT_GE(at, 0);
        const char* appended[] = {"morph4", "morph4d", "morph5", "morph5d", "morph6", "morph6d"};
        for (int i = 0; i < 6; ++i)
            EXPECT_EQ(ids[at + 1 + i], appended[i]) << "appended, so saved plugin state keeps its order";
        auto* on = dynamic_cast<juce::AudioParameterBool*>(findParam(*module, "morph4d"));
        ASSERT_NE(on, nullptr);
        EXPECT_FALSE(on->get());
    }
    const auto channelOf = [](const std::vector<ModulationTarget>& targets, const juce::String& id) {
        for (const auto& t : targets)
            if (t.paramId == id && t.knobOnly)
                return t.channelIndex;
        return -1;
    };
    EXPECT_EQ(channelOf(lfo.getModulationTargets(), "morph4"), 8);
    EXPECT_EQ(channelOf(lfo.getModulationTargets(), "morph6"), 10);
    EXPECT_EQ(channelOf(filter.getModulationTargets(), "morph4"), 36);
    EXPECT_EQ(channelOf(filter.getModulationTargets(), "morph6"), 38);
}

TEST(MorphDirections, LongAndShortPositionsSurviveSaveAndLoad) {
    LFOModule lfo, loaded;
    auto shapes = lfoShapes(2);
    shapes.shapes[0].position = {0.1f, 0.2f};
    shapes.shapes[1].position = {0.1f, 0.2f, 0.3f, 0.4f, 0.5f, 0.6f};
    lfo.setCustomShapes(shapes);
    loaded.setExtraState(lfo.getExtraState());
    const auto& back = loaded.getCustomShapes().shapes;
    ASSERT_EQ(back.size(), 2u);
    EXPECT_EQ(back[0].position.size(), 2u);
    ASSERT_EQ(back[1].position.size(), 6u);
    EXPECT_FLOAT_EQ(back[1].position[5], 0.6f);
}

TEST(MorphDirections, ModelAuthoredPositionsStopAtSixAndStayInTheMap) {
    const auto list = juce::JSON::parse(R"([{"position": [2, -1, "x", 0.25, 1000, 0.75, 0.9, 0.9]}])");
    auto shapes = morph::shapesFromVar(list, LfoCustomWave::defaultWave(), true);
    morph::sanitiseShapes(shapes);
    ASSERT_EQ(shapes.size(), 1u);
    EXPECT_EQ(shapes[0].position, (std::vector<float>{1.0f, 0.0f, 0.5f, 0.25f, 1.0f, 0.75f}));
}
