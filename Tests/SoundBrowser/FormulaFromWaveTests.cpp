// A drawn curve always becomes a formula: over every pen, corners, jumps, bends, hand-drawn strokes and curves of as
// many points as a curve holds, there is a text, it reads, and what it draws is the curve.
#include "Modules/Lfo/LfoCustomWave.h"
#include "Modules/Shapes/FormulaFromWave.h"
#include "Modules/Shapes/ShapeFormula.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDrawStroke.h"
#include <algorithm>
#include <gtest/gtest.h>
#include <random>

using synth::LfoCustomWave;
using synth::shapes::formulaFromWave;
using synth::shapes::ShapeFormula;

namespace {

LfoCustomWave waveOf(std::vector<LfoCustomWave::Point> points) {
    LfoCustomWave wave;
    wave.points = std::move(points);
    wave.sanitise();
    return wave;
}

// Measured here by itself, on samples the fit does not use. `beside` is how far sideways a jump may land.
float missBetween(const LfoCustomWave& wave, const ShapeFormula& formula, float beside = 0.0025f) {
    float worst = 0.0f;
    for (int i = 1; i < 700; ++i) {
        const float phase = (float)i / 700.0f;
        const float got = 0.5f + 0.5f * formula.evaluate(2.0 * phase - 1.0);
        float lo = 1.0f, hi = 0.0f;
        for (int k = -4; k <= 4; ++k) {
            const float y = wave.evaluate(juce::jlimit(0.0f, 0.9999f, phase + beside * (float)k / 4.0f));
            lo = juce::jmin(lo, y);
            hi = juce::jmax(hi, y);
        }
        for (const auto& point : wave.points) // the top of a steep stretch lies between those nine
            if (std::abs(point.x - phase) <= beside) {
                lo = juce::jmin(lo, point.y);
                hi = juce::jmax(hi, point.y);
            }
        worst = juce::jmax(worst, got - hi, lo - got);
    }
    return worst;
}

juce::String expectFormulaFor(const LfoCustomWave& wave, const juce::String& what) {
    const auto fitted = formulaFromWave(wave);
    EXPECT_TRUE(fitted.text.containsNonWhitespaceChars()) << what;
    EXPECT_LE(fitted.text.length(), ShapeFormula::kMaxLength) << what;
    const auto parsed = ShapeFormula::parse(fitted.text);
    EXPECT_TRUE(parsed.formula.has_value()) << what << ": " << parsed.problem << " in " << fitted.text;
    if (parsed.formula.has_value())
        EXPECT_LE(missBetween(wave, *parsed.formula), synth::shapes::kMostMiss + 0.005f) << what << ": " << fitted.text;
    EXPECT_LE(fitted.miss, synth::shapes::kMostMiss) << what;
    return fitted.text;
}

} // namespace

TEST(FormulaFromWave, WritesPlainShapesTheWayAPersonWould) {
    EXPECT_EQ(formulaFromWave(waveOf({{0, 0, 0}, {1, 1, 0}})).text, "x");
    EXPECT_EQ(formulaFromWave(waveOf({{0, 0.5f, 0}, {1, 0.5f, 0}})).text, "0");
    EXPECT_EQ(formulaFromWave(waveOf({{0, 1, 0}, {0.5f, 0, 0}, {1, 1, 0}})).text, "2*abs(x)-1");
    EXPECT_EQ(formulaFromWave(waveOf({{0, 0, 0}, {0.5f, 0, 0}, {0.5f, 1, 0}, {1, 1, 0}})).text, "sign(x)");
}

TEST(FormulaFromWave, AWholeSineIsOneSine) {
    synth::ui::ShapeDrawStroke stroke;
    stroke.shape = synth::ui::DrawShape::Sine;
    stroke.lo = 0.0f;
    stroke.hi = 1.0f;
    const auto drawn = synth::ui::commitOnCurve(waveOf({{0, 0.5f, 0}, {1, 0.5f, 0}}), stroke);
    const auto text = expectFormulaFor(drawn.curve, "sine pen");
    EXPECT_TRUE(text.contains("sin(") || text.contains("cos(")) << text;
    EXPECT_LT(text.length(), 60) << text;
}

TEST(FormulaFromWave, EveryPenAtEveryCountAndPlaceHasAFormula) {
    using synth::ui::DrawShape;
    const auto flat = waveOf({{0, 0.5f, 0}, {1, 0.5f, 0}});
    for (const auto shape : {DrawShape::Line, DrawShape::Sine, DrawShape::Triangle, DrawShape::Saw, DrawShape::Square})
        for (const int cycles : {1, 2, 3, 7, 16, 40})
            for (const double from : {0.0, 0.125, 0.4}) {
                synth::ui::ShapeDrawStroke stroke;
                stroke.shape = shape;
                stroke.x0 = from;
                stroke.x1 = from == 0.0 ? 1.0 : from + 0.45;
                stroke.y0 = 0.1f;
                stroke.y1 = 0.95f;
                stroke.lo = 0.05f;
                stroke.hi = 1.0f;
                stroke.cycleWidth = (stroke.x1 - stroke.x0) / cycles;
                expectFormulaFor(synth::ui::commitOnCurve(flat, stroke).curve,
                                 juce::String(synth::ui::drawShapeName(shape)) + " x" + juce::String(cycles) +
                                     " from " + juce::String(from));
            }
}

TEST(FormulaFromWave, HandDrawnStrokesHaveAFormula) {
    std::mt19937 random(3240);
    std::uniform_real_distribution<float> any(0.0f, 1.0f);
    const auto flat = waveOf({{0, 0.5f, 0}, {1, 0.5f, 0}});
    for (int n = 0; n < 40; ++n) {
        synth::ui::ShapeDrawStroke stroke;
        stroke.shape = synth::ui::DrawShape::Free;
        const float from = n % 3 == 0 ? 0.0f : 0.3f * any(random), to = n % 3 == 0 ? 1.0f : 0.6f + 0.4f * any(random);
        float y = any(random), speed = 0.0f;
        const int samples = 30 + n * 5;
        for (int i = 0; i < samples; ++i) {
            speed = 0.8f * speed + 0.12f * (any(random) - 0.5f);
            y = juce::jlimit(0.0f, 1.0f, y + speed + (n % 4 == 0 && i % 17 == 0 ? any(random) - 0.5f : 0.0f));
            stroke.freehand.push_back({from + (to - from) * (float)i / (float)(samples - 1), y, 0.0f});
        }
        expectFormulaFor(synth::ui::commitOnCurve(flat, stroke).curve, "stroke " + juce::String(n));
    }
}

TEST(FormulaFromWave, RandomCornersJumpsAndBendsHaveAFormula) {
    std::mt19937 random(8);
    std::uniform_real_distribution<float> any(0.0f, 1.0f);
    for (const int points : {2, 3, 5, 9, 11, 12, 30, 80, LfoCustomWave::kMaxPoints})
        for (int kind = 0; kind < 6; ++kind) {
            std::vector<LfoCustomWave::Point> all;
            for (int i = 0; i < points; ++i) {
                const bool jump = kind % 3 == 1 && i > 0 && i % 4 == 0;
                all.push_back(
                    {jump ? all.back().x : any(random), any(random), kind >= 3 ? 2.0f * any(random) - 1.0f : 0.0f});
            }
            std::stable_sort(all.begin(), all.end(), [](const auto& a, const auto& b) { return a.x < b.x; });
            if (kind % 3 == 2)
                for (auto& p : all)
                    p.y = p.y > 0.5f ? 1.0f : 0.0f;
            expectFormulaFor(waveOf(all), juce::String(points) + " points, kind " + juce::String(kind));
        }
}

TEST(FormulaFromWave, AwkwardCurvesHaveAFormula) {
    expectFormulaFor(waveOf({{0, 0, 0}, {0, 1, 0}, {1, 0.3f, 0}}), "a jump at the very start");
    expectFormulaFor(waveOf({{0, 0.2f, 0}, {1, 0.8f, 0}, {1, 0, 0}}), "a jump at the very end");
    expectFormulaFor(waveOf({{0, 0, 0}, {0, 1, 0}, {1, 1, 0}, {1, 0, 0}}), "a jump at both ends");
    expectFormulaFor(waveOf({{0, 0, 0}, {0.4999f, 0, 0}, {0.5001f, 1, 0}, {1, 1, 0}}), "nearly a jump");
    expectFormulaFor(waveOf({{0, 0, 0}, {0.499f, 0, 0}, {0.5f, 1, 0}, {0.501f, 0, 0}, {1, 0, 0}}), "a needle");
    expectFormulaFor(waveOf({{0, 0, 0}, {0.5f, 1, 0}, {0.5f, 0, 0}, {0.5f, 1, 0}, {1, 0, 0}}), "three at one place");
    expectFormulaFor(waveOf({{0, 0, 1}, {1, 1, 0}}), "the strongest bend up");
    expectFormulaFor(waveOf({{0, 0, -1}, {1, 1, 0}}), "the strongest bend down");
    using Preset = LfoCustomWave::Preset;
    for (const auto preset : {Preset::Triangle, Preset::RampUp, Preset::RampDown, Preset::Square, Preset::Pulse,
                              Preset::Steps4, Preset::SoftSine})
        expectFormulaFor(LfoCustomWave::preset(preset), "preset " + juce::String((int)preset));
}

TEST(FormulaFromWave, AFormulaDrawnAndReadBackStaysTheSameShape) {
    for (const char* text : {"sin(3*pi*x)*x", "2*abs(x)-1", "sign(sin(2*pi*x))", "floor(2*x+2)/1.5-1",
                             "cos(6*pi*x)*exp(-2*(x+1))", "x^3"}) {
        const auto parsed = ShapeFormula::parse(text);
        ASSERT_TRUE(parsed.formula.has_value());
        expectFormulaFor(synth::shapes::waveFromFormula(*parsed.formula), text);
    }
}
