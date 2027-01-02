// ShownShapeDirectionsTests.cpp -- the shown curve with Morph 4 on: the blend a card or a shape window draws is what
// the module puts out, measured on its own audio, and the ring sits on a shape only when it does so in every direction.
#include "../../../Modules/Filter/CustomFilterTestHelpers.h"
#include "MorphHostRigs.h"
#include "UI/Layout/PointEditing/LineMorph.h"
#include "UI/ModuleViews/ShapeEditor/Formula/FormulaField.h"
#include "UI/ModuleViews/ShapeEditor/Formula/ShapeFormulaRow.h"

using namespace synth::ui;
using namespace synth::ui::test;

namespace {

constexpr double kRate = synth::test::kTestSampleRate;
constexpr int kBlock = 512;

float shownAt(CurveEditorComponent& curve, float x) {
    const auto at = curve.getModel().playheadForX((double)x);
    return curve.getModel().valueAt(at.segment, at.progress);
}

/** Shapes that differ in Morph 4 as well as on the map; the last one stands at its far end. */
std::vector<float> placeOf(int i) {
    static const std::vector<std::vector<float>> places = {{0.1f, 0.2f, 0.2f, 0.1f},
                                                           {0.9f, 0.2f, 0.5f, 0.2f},
                                                           {0.5f, 0.9f, 0.8f, 0.0f},
                                                           {0.2f, 0.8f, 0.5f, 0.3f},
                                                           {0.6f, 0.5f, 0.5f, 1.0f}};
    return places[(size_t)i];
}

/** A host whose module holds `count` such shapes, with 3D and Morph 4 on. */
std::unique_ptr<MorphHost> makeDirectionsHost(bool lfo, bool window, int count) {
    auto host = makeMorphHost(lfo, window);
    if (lfo) {
        using Preset = synth::LfoCustomWave::Preset;
        const Preset presets[] = {Preset::RampUp, Preset::RampDown, Preset::Triangle, Preset::SoftSine, Preset::Square};
        synth::LfoCustomShapes list;
        for (int i = 0; i < count; ++i)
            list.shapes.push_back({"s" + juce::String(i), synth::LfoCustomWave::preset(presets[i]), placeOf(i)});
        dynamic_cast<LFOModule*>(host->node->getProcessor())->setCustomShapes(list);
        host->setParam("mode", 0.0f);
        host->setParam("rateHz", 5.0f);
        host->setParam("bipolar", 0.0f);
        host->setParam("level", 1.0f);
    } else {
        synth::CustomFilterShapes list;
        for (int i = 0; i < count; ++i) {
            const float db = -4.0f * (float)i;
            list.shapes.push_back(synth::test::makeShape(
                "s" + juce::String(i), {{20.0f, db}, {1000.0f, i == 4 ? 12.0f : db}, {20000.0f, db}}, placeOf(i)));
        }
        dynamic_cast<FilterModule*>(host->node->getProcessor())->setCustomShapes(list);
    }
    host->setParam("morph3d", 1.0f);
    host->setParam("morph4d", 1.0f);
    host->setParam("morphZ", 0.4f);
    host->node->getProcessor()->prepareToPlay(kRate, kBlock);
    host->moveRing(0.4f, 0.4f);
    return host;
}

/** One block with `cv` on the Morph 4 jack; `impulse` on the Filter's input. Returns what comes out. */
std::vector<float> renderBlock(MorphHost& host, float cv, bool impulse = false) {
    auto& module = *host.node->getProcessor();
    const bool lfo = dynamic_cast<LFOModule*>(&module) != nullptr;
    juce::AudioBuffer<float> buffer(lfo ? (int)LFOModule::kNumInputs : (int)FilterModule::kNumChannels, kBlock);
    buffer.clear();
    const int jack = lfo ? (int)LFOModule::kMorph4Channel : (int)FilterModule::kMorph4CVChannel;
    for (int i = 0; i < kBlock; ++i)
        buffer.setSample(jack, i, cv);
    if (impulse)
        buffer.setSample(0, 0, 1.0f);
    juce::MidiBuffer midi;
    module.processBlock(buffer, midi);
    return {buffer.getReadPointer(0), buffer.getReadPointer(0) + kBlock};
}

/** The largest distance between the shown curve and the module's own output, over the curve's height (0..1). */
float distanceFromSound(MorphHost& host, float cv) {
    float worst = 0.0f;
    if (auto* lfo = dynamic_cast<LFOModule*>(host.node->getProcessor())) {
        for (int b = 0; b < 40; ++b) { // two cycles, so every phase is heard
            const double start = lfo->getPhaseForUI();
            const auto out = renderBlock(host, cv);
            if (b < 20)
                continue; // the level ramps in first
            for (int i = 0; i < kBlock; i += 16) {
                const double phase = std::fmod(start + 5.0 * i / kRate, 1.0);
                if (std::abs(phase - 0.5) < 0.01 || phase < 0.01 || phase > 0.99)
                    continue; // a jump of the wave falls between two entries of the table
                worst = juce::jmax(worst, std::abs(out[(size_t)i] - shownAt(host.curve(), (float)phase)));
            }
        }
        return worst;
    }
    for (int b = 0; b < 60; ++b)
        renderBlock(host, cv);
    std::vector<float> response;
    for (int b = 0; b < 16; ++b) {
        const auto out = renderBlock(host, cv, b == 0);
        response.insert(response.end(), out.begin(), out.end());
    }
    for (const float hz : synth::test::logFrequencies(80.0f, 8000.0f, 24)) {
        const float shown = shownAt(host.curve(), synth::CustomFilterShapes::hzToX(hz));
        const float heard = synth::CustomFilterShapes::dbToY(synth::test::magnitudeDb(response, hz));
        worst = juce::jmax(worst, std::abs(shown - heard));
    }
    return worst;
}

void forEachDirectionsHost(int count, const std::function<void(MorphHost&, float)>& check) {
    for (const bool lfo : {true, false})
        for (const bool window : {false, true}) {
            SCOPED_TRACE(juce::String(lfo ? "LFO " : "Filter ") + (window ? "window" : "card"));
            auto host = makeDirectionsHost(lfo, window, count);
            check(*host, lfo ? 0.01f : 0.025f); // the Filter is measured on its impulse response
        }
}

} // namespace

TEST_F(ModuleComponentTest, WithMorph4OnTheShownBlendIsWhatTheModulePutsOut) {
    forEachDirectionsHost(5, [](MorphHost& host, float tolerance) {
        ASSERT_TRUE(host.curve().isReadOnly()) << "the ring is selected";
        std::vector<float> middle;
        struct Place {
            const char* name;
            float knob, cv;
        };
        for (const auto& place : {Place{"centred", 0.5f, 0.0f}, Place{"knob off-centre", 0.95f, 0.0f},
                                  Place{"cable away from the knob", 0.5f, 0.45f}}) {
            SCOPED_TRACE(place.name);
            host.setParam("morph4", place.knob);
            renderBlock(host, place.cv);
            host.tick();
            EXPECT_LT(distanceFromSound(host, place.cv), tolerance);

            std::vector<float> line;
            float moved = 0.0f;
            for (int i = 0; i < 64; ++i)
                line.push_back(shownAt(host.curve(), ((float)i + 0.5f) / 64.0f));
            if (middle.empty())
                middle = line;
            for (size_t i = 0; i < line.size(); ++i)
                moved = juce::jmax(moved, std::abs(line[i] - middle[i]));
            if (place.knob + place.cv > 0.9f)
                EXPECT_GT(moved, 4.0f * tolerance) << "Morph 4 moves the sound, so it must move the curve";
        }

        // Without the direction the blend is another one, so a curve that ignored Morph 4 would fail above.
        const auto with = host.adapter->readCursor();
        auto without = with;
        without.extra.mask = 0;
        const auto a = host.adapter->blendCurveAt(with), b = host.adapter->blendCurveAt(without);
        float apart = 0.0f;
        for (int i = 0; i < 64; ++i)
            apart = juce::jmax(apart, std::abs(a.evaluate((float)i / 64.0f) - b.evaluate((float)i / 64.0f)));
        EXPECT_GT(apart, 2.0f * tolerance);
    });
}

TEST_F(ModuleComponentTest, Morph4WithTooFewShapesChangesNeitherTheShownBlendNorTheSound) {
    forEachDirectionsHost(4, [](MorphHost& host, float tolerance) {
        for (const float knob : {0.5f, 0.95f}) {
            SCOPED_TRACE(knob);
            host.setParam("morph4", knob);
            renderBlock(host, 0.0f);
            host.tick();
            EXPECT_LT(distanceFromSound(host, 0.0f), tolerance);
        }
        auto cursor = host.adapter->readCursor();
        const auto shown = host.adapter->blendCurveAt(cursor);
        cursor.extra.mask = 0;
        EXPECT_TRUE(shown == host.adapter->blendCurveAt(cursor));
    });
}

TEST_F(ModuleComponentTest, TheRingSitsOnAShapeOnlyWhenMorph4DoesToo) {
    forEachDirectionsHost(5, [](MorphHost& host, float) {
        const auto place = placeOf(1);
        host.clickDot(1);
        host.setParam("morphZ", place[2]);
        host.setParam("morph4", place[3]);
        host.moveRing(place[0], place[1]);
        ASSERT_EQ(host.controller().shownShape(), 1);
        EXPECT_TRUE(host.controller().ringSitsOn(1));
        EXPECT_TRUE(host.curve().isMarkerDotAllowed());
        host.setParam("morph4", 1.0f);
        host.tick();
        EXPECT_FALSE(host.controller().ringSitsOn(1)) << "over the dot, but far from it in Morph 4";
        EXPECT_FALSE(host.curve().isMarkerDotAllowed());
    });
}

TEST_F(ModuleComponentTest, SwitchingMorph4EasesTheShownBlendThere) {
    forEachDirectionsHost(5, [](MorphHost& host, float) {
        host.setParam("morph4", 1.0f);
        host.tick();
        auto& curve = host.curve();
        curve.forceShownGlideForTest(true);
        const auto before = curve.getDrawnCurvePointsForTest();
        host.setParam("morph4d", 0.0f);
        host.tick();
        curve.stepShownGlideForTest(0.0);
        const auto first = curve.getDrawnCurvePointsForTest();
        curve.stepShownGlideForTest(1000.0);
        const auto after = curve.getDrawnCurvePointsForTest();
        const auto apart = [](const auto& a, const auto& b) {
            float worst = 0.0f;
            for (float x = b.front().x + 1.0f; x < b.back().x - 1.0f; x += 4.0f)
                worst = juce::jmax(worst, std::abs(line_morph::lineYAt(a, x) - line_morph::lineYAt(b, x)));
            return worst;
        };
        ASSERT_GT(apart(before, after), 4.0f);
        EXPECT_LT(apart(before, first), 1.5f) << "the first frame is what was drawn";
    });
}

// The formula beside the LFO window's curve belongs to the shown shape; the blend has none to read or type.
TEST_F(ModuleComponentTest, TheFormulaFollowsTheShownShapeAndIsGreyOnTheBlend) {
    auto host = makeMorphHost(true, true);
    auto* row = host->window->getFormulaRow();
    ASSERT_NE(row, nullptr);
    host->clickDot(1);
    host->tick();
    EXPECT_TRUE(row->getField().isEnabled());
    const auto square = row->getField().getFormula();
    EXPECT_TRUE(square.isNotEmpty());
    host->clickRing();
    host->tick();
    EXPECT_FALSE(row->getField().isEnabled());
    EXPECT_TRUE(row->getField().getFormula().isEmpty());
    host->clickDot(2);
    host->tick();
    EXPECT_TRUE(row->getField().isEnabled());
    EXPECT_NE(row->getField().getFormula(), square);
}
