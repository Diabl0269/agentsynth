// Curves with smooth points, and the drawing and formula that follow each other: a smooth curve runs through its points
// and never past them, is saved, redrawn with few points and always written as a formula; whichever side was edited
// last leads.
#include "Modules/Shapes/DrawnFormula.h"
#include "Modules/Shapes/FewPoints.h"
#include "UI/ModuleViews/CurveEditor/CurveEditorComponent.h"
#include "UI/ModuleViews/CurveEditor/CurveWaveConversion.h"
#include "UI/ModuleViews/ShapeEditor/ShapeDrawStroke.h"
#include <gtest/gtest.h>
#include <random>

using synth::LfoCustomWave;
using synth::shapes::DrawnFormula;
using synth::shapes::ShapeFormula;

namespace {

LfoCustomWave smoothWave(std::vector<std::pair<float, float>> places) {
    LfoCustomWave wave;
    wave.points.clear();
    for (const auto& [x, y] : places)
        wave.points.push_back({x, y, 0.0f, x > 0.0f && x < 1.0f});
    return wave;
}

float worstBetween(const LfoCustomWave& a, const LfoCustomWave& b) {
    float worst = 0.0f;
    for (int i = 0; i < 2000; ++i)
        worst = std::max(worst, std::abs(a.evaluate((float)i / 2000.0f) - b.evaluate((float)i / 2000.0f)));
    return worst;
}

} // namespace

TEST(SmoothPoints, TheCurveRunsThroughEveryPointAndNeverPastThem) {
    std::mt19937 random(5);
    std::uniform_real_distribution<float> any(0.0f, 1.0f);
    for (int run = 0; run < 60; ++run) {
        std::vector<std::pair<float, float>> places{{0.0f, any(random)}};
        for (int i = 1; i < 9; ++i)
            places.push_back({(float)i / 9.0f, any(random)});
        places.push_back({1.0f, any(random)});
        const auto wave = smoothWave(places);
        for (size_t i = 0; i + 1 < places.size(); ++i) {
            const auto [x0, y0] = places[i];
            const auto [x1, y1] = places[i + 1];
            EXPECT_NEAR(wave.evaluate(x0), y0, 1e-4f);
            for (int k = 1; k < 20; ++k) {
                const float y = wave.evaluate(x0 + (x1 - x0) * (float)k / 20.0f);
                EXPECT_GE(y, std::min(y0, y1) - 1e-4f);
                EXPECT_LE(y, std::max(y0, y1) + 1e-4f);
            }
        }
    }
}

TEST(SmoothPoints, TheSlopeIsTheSameOnBothSides) {
    const auto wave = smoothWave({{0, 0}, {0.3f, 0.3f}, {0.6f, 0.9f}, {1, 1}});
    for (const float x : {0.3f, 0.6f}) {
        const float before = (wave.evaluate(x) - wave.evaluate(x - 0.002f)) / 0.002f;
        const float after = (wave.evaluate(x + 0.002f) - wave.evaluate(x)) / 0.002f;
        EXPECT_NEAR(before, after, 0.06f) << x;
    }
}

TEST(SmoothPoints, TheyAreSavedAndAnOlderCurveReadsAsCorners) {
    const auto wave = smoothWave({{0, 0}, {0.3f, 0.8f}, {0.6f, 0.1f}, {1, 1}});
    EXPECT_TRUE(LfoCustomWave::fromVar(juce::JSON::parse(juce::JSON::toString(wave.toVar()))) == wave);
    const auto old = LfoCustomWave::fromVar(juce::JSON::parse(
        R"({"version":1,"points":[{"x":0,"y":0,"bend":0},{"x":0.5,"y":1,"bend":0},{"x":1,"y":0,"bend":0}]})"));
    EXPECT_FALSE(old.hasSmoothPoints());
}

TEST(SmoothPoints, TheEndsAreAlwaysCorners) {
    LfoCustomWave wave;
    wave.points = {{0, 0, 0, true}, {0.5f, 1, 0, true}, {1, 0, 0, true}};
    wave.sanitise();
    EXPECT_FALSE(wave.points.front().smooth);
    EXPECT_TRUE(wave.points[1].smooth);
    EXPECT_FALSE(wave.points.back().smooth);
}

TEST(SmoothPoints, StraightLinesFollowTheSameCurve) {
    const auto wave = smoothWave({{0, 0.2f}, {0.2f, 0.9f}, {0.5f, 0.1f}, {0.8f, 0.7f}, {1, 0.4f}});
    const auto lines = wave.asStraightLines();
    EXPECT_FALSE(lines.hasSmoothPoints());
    for (const auto& p : lines.points)
        EXPECT_EQ(p.bend, 0.0f);
    EXPECT_LT(worstBetween(wave, lines), 0.006f);
}

TEST(SmoothPoints, TheEditorsModelKeepsThemAndDrawsTheSameCurve) {
    const auto wave = smoothWave({{0, 0.2f}, {0.2f, 0.9f}, {0.5f, 0.1f}, {1, 0.4f}});
    const auto model = synth::ui::curveModelFromWave(wave);
    EXPECT_TRUE(model.getNode(1).smooth);
    EXPECT_FALSE(model.isBendable(0)) << "a stretch beside a smooth point has no bend";
    EXPECT_TRUE(synth::ui::waveFromCurveModel(model) == wave);
}

TEST(FewPoints, ADenseSineTakesAHandfulAndCornersStaySharp) {
    std::vector<LfoCustomWave::Point> sine, peak;
    for (int i = 0; i <= 400; ++i) {
        const float x = (float)i / 400.0f;
        sine.push_back({x, 0.5f + 0.5f * std::sin(x * juce::MathConstants<float>::twoPi)});
        peak.push_back({x, 1.0f - 2.0f * std::abs(x - 0.5f)});
    }
    const auto few = synth::shapes::fewPoints(sine, 0.01f, 64);
    ASSERT_TRUE(few.has_value());
    EXPECT_LE(few->size(), 13u);
    LfoCustomWave wave;
    wave.points = *few;
    for (const auto& p : sine)
        EXPECT_NEAR(wave.evaluate(juce::jmin(p.x, 0.99999f)), p.y, 0.011f);

    const auto corner = synth::shapes::fewPoints(peak, 0.01f, 64);
    ASSERT_TRUE(corner.has_value());
    ASSERT_EQ(corner->size(), 3u);
    EXPECT_FALSE((*corner)[1].smooth);
    EXPECT_NEAR((*corner)[1].x, 0.5f, 1e-3f);
}

TEST(FewPoints, SaysNothingWhenItWouldTakeMoreThanItMay) {
    std::vector<LfoCustomWave::Point> zigzag;
    for (int i = 0; i <= 64; ++i)
        zigzag.push_back({(float)i / 64.0f, i % 2 == 0 ? 0.0f : 1.0f});
    EXPECT_FALSE(synth::shapes::fewPoints(zigzag, 0.01f, 20).has_value());
    EXPECT_TRUE(synth::shapes::fewPoints(zigzag, 0.01f, 65).has_value());
}

TEST(DrawnFormula, WhicheverSideWasEditedLastLeads) {
    DrawnFormula shape;
    EXPECT_FALSE(shape.isUsable());
    shape.type("sin(pi*x)");
    EXPECT_FALSE(shape.isDrawn());
    EXPECT_EQ(shape.getText(), "sin(pi*x)");
    EXPECT_NEAR(shape.getPicture().evaluate(0.75f), 1.0f, 0.01f);
    EXPECT_LE(shape.getPicture().points.size(), 20u) << "a formula is pictured with points one can drag";
    EXPECT_TRUE(shape.getMatchText().isEmpty());

    shape.type("sin(3*pi*x)*x");
    EXPECT_LE(shape.getPicture().points.size(), 40u);
    for (const char* curved : {"sin(pi*x)", "sin(3*pi*x)*x", "x^2", "cos(5*pi*x)*0.5"}) {
        shape.type(curved);
        const auto& points = shape.getPicture().points;
        EXPECT_LE(points.size(), 64u) << curved;
        for (size_t i = 1; i + 1 < points.size(); ++i)
            EXPECT_TRUE(points[i].smooth) << curved << " has a corner at " << points[i].x;
    }
    shape.type("abs(x)");
    ASSERT_EQ(shape.getPicture().points.size(), 3u);
    EXPECT_FALSE(shape.getPicture().points[1].smooth) << "a corner in the formula stays one";
    shape.type("sign(x)");
    EXPECT_NEAR(shape.getPicture().evaluate(0.498f), 0.0f, 1e-3f) << "a jump stays a jump";
    EXPECT_NEAR(shape.getPicture().evaluate(0.502f), 1.0f, 1e-3f);

    LfoCustomWave ramp;
    ramp.points = {{0, 0, 0}, {1, 1, 0}};
    shape.draw(ramp);
    EXPECT_TRUE(shape.isDrawn());
    EXPECT_EQ(shape.getText(), "x");
    EXPECT_FALSE(shape.getFormula().has_value());
    EXPECT_EQ(shape.getMatchText(), "Matches your drawing");
    EXPECT_TRUE(shape.getWave() == ramp) << "a drawing plays as drawn";
}

TEST(DrawnFormula, AMistakeKeepsTheLastPictureAndCannotBeUsed) {
    DrawnFormula shape;
    shape.type("x");
    const auto picture = shape.getPicture();
    shape.type("x+");
    EXPECT_FALSE(shape.isUsable());
    EXPECT_TRUE(shape.getProblem().isNotEmpty());
    EXPECT_TRUE(shape.getPicture() == picture);
    shape.type("x");
    EXPECT_TRUE(shape.isUsable());
}

// Drawings of every kind a person makes, one after another in one box: there is a formula each time, it reads, and it
// draws the drawing again.
TEST(DrawnFormula, AnythingDrawnHasAFormulaThatDrawsItAgain) {
    using synth::ui::DrawShape;
    std::mt19937 random(3240);
    std::uniform_real_distribution<float> any(0.0f, 1.0f);
    const DrawShape pens[] = {DrawShape::Free, DrawShape::Line,   DrawShape::Sine, DrawShape::Triangle,
                              DrawShape::Saw,  DrawShape::Square, DrawShape::Steps};
    DrawnFormula shape;
    shape.type("0");
    for (int run = 0; run < 60; ++run) {
        synth::ui::ShapeDrawStroke stroke;
        stroke.shape = pens[run % 7];
        stroke.roundsPoints = true;
        stroke.x0 = 0.7 * any(random);
        stroke.x1 = stroke.x0 + 0.1 + 0.2 * any(random);
        stroke.y0 = any(random);
        stroke.y1 = any(random);
        stroke.lo = 0.4f * any(random);
        stroke.hi = 0.6f + 0.4f * any(random);
        stroke.cycleWidth = stroke.shape == DrawShape::Steps ? 1.0 / 16 : (stroke.x1 - stroke.x0) / 2;
        float y = any(random);
        for (int i = 0; i <= 40; ++i) {
            y = juce::jlimit(0.0f, 1.0f, y + 0.2f * (any(random) - 0.5f));
            stroke.freehand.push_back({(float)(stroke.x0 + (stroke.x1 - stroke.x0) * i / 40.0), y});
        }
        const auto drawn = synth::ui::commitOnCurve(shape.getPicture(), stroke);
        ASSERT_TRUE(drawn.changed) << run << ": " << drawn.refusal;
        shape.draw(drawn.curve);
        ASSERT_TRUE(shape.getText().isNotEmpty()) << run;
        EXPECT_TRUE(shape.getMatchText().isNotEmpty()) << run;
        const auto read = ShapeFormula::parse(shape.getText());
        ASSERT_TRUE(read.formula.has_value()) << run << ": " << read.problem;
        const auto again = synth::shapes::waveFromFormula(*read.formula);
        double apart = 0.0;
        for (int i = 0; i < 1000; ++i)
            apart += std::abs(again.evaluate((float)i / 1000.0f) - drawn.curve.evaluate((float)i / 1000.0f)) / 1000.0;
        EXPECT_LT(apart, 0.02) << run << ": " << shape.getText();
    }
}
