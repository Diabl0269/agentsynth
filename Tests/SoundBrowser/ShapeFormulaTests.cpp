// The formula reader: what it accepts and works out, the plain words it answers a mistake with, its limits, and the
// curve a formula becomes.
#include "LongFormula.h"
#include "Modules/Lfo/LfoCustomWave.h"
#include "Modules/Shapes/ShapeFormula.h"
#include <cmath>
#include <gtest/gtest.h>

using synth::LfoCustomWave;
using synth::shapes::ShapeFormula;
using synth::shapes::waveFromFormula;

namespace {

float at(const juce::String& text, double x, double w = 0.0) {
    const auto parsed = ShapeFormula::parse(text, ShapeFormula::Variables::xAndW);
    EXPECT_TRUE(parsed.formula.has_value()) << text << ": " << parsed.problem;
    return parsed.formula.has_value() ? parsed.formula->evaluate(x, w) : -99.0f;
}

juce::String problemWith(const juce::String& text) {
    const auto parsed = ShapeFormula::parse(text);
    EXPECT_FALSE(parsed.formula.has_value()) << text;
    return parsed.problem;
}

LfoCustomWave waveOf(const juce::String& text) {
    const auto parsed = ShapeFormula::parse(text);
    EXPECT_TRUE(parsed.formula.has_value()) << text << ": " << parsed.problem;
    return parsed.formula.has_value() ? waveFromFormula(*parsed.formula) : LfoCustomWave{};
}

} // namespace

TEST(ShapeFormula, ReadsNumbersOperatorsBracketsAndFunctions) {
    struct Case {
        const char* text;
        double x;
        double expected;
    };
    const Case cases[] = {
        {"0.5", 0.0, 0.5},
        {".25", 0.0, 0.25},
        {"x", -0.3, -0.3},
        {"X", 0.3, 0.3},
        {"  x  *  0.5  ", 0.4, 0.2},
        {"0.1+0.2*0.3", 0.0, 0.16},
        {"(0.1+0.2)*0.3", 0.0, 0.09},
        {"0.9-0.3-0.2", 0.0, 0.4},
        {"0.8/2/2", 0.0, 0.2},
        {"-x^2", 0.5, -0.25},     // the power first, then the sign
        {"2^-1", 0.0, 0.5},       // a signed power
        {"2^3^2/1024", 0.0, 0.5}, // 2^(3^2)
        {"--x", 0.5, 0.5},
        {"+x", 0.5, 0.5},
        {"sin(3*pi*x)*x", 0.5, std::sin(1.5 * juce::MathConstants<double>::pi) * 0.5},
        {"SIN(PI*x)", 0.5, 1.0},
        {"cos(pi*x)", 1.0, -1.0},
        {"tan(x)", 0.5, std::tan(0.5)},
        {"abs(x)", -0.7, 0.7},
        {"sqrt(x)", 0.25, 0.5},
        {"exp(x-1)", 1.0, 1.0},
        {"log(x)", 0.5, std::log(0.5)},
        {"floor(x)", 0.5, 0.0},
        {"floor(x)", -0.5, -1.0},
        {"sign(x)", -0.2, -1.0},
        {"sign(x)", 0.0, 0.0},
        {"min(x, 0.2)", 0.7, 0.2},
        {"max(x, 0.2)", -0.7, 0.2},
        {"max(min(x, 0.5), -0.5)", 0.9, 0.5},
    };
    for (const auto& c : cases)
        EXPECT_NEAR(at(c.text, c.x), c.expected, 1e-6) << c.text << " at " << c.x;
    EXPECT_NEAR(at("x*w", 0.5, 0.5), 0.25, 1e-6);
}

TEST(ShapeFormula, AResultThatIsNoNumberIsZeroAndTheRestIsClamped) {
    EXPECT_EQ(at("1/x", 0.0), 0.0f);
    EXPECT_EQ(at("-1/x", 0.0), 0.0f);
    EXPECT_EQ(at("x/x", 0.0), 0.0f);
    EXPECT_EQ(at("log(x)", 0.0), 0.0f);
    EXPECT_EQ(at("log(x)", -1.0), 0.0f);
    EXPECT_EQ(at("sqrt(x)", -0.5), 0.0f);
    EXPECT_EQ(at("exp(exp(exp(9)))", 0.0), 0.0f);
    EXPECT_EQ(at("min(sqrt(x), 0.5)", -1.0), 0.0f) << "min and max pass a bad number on";
    EXPECT_EQ(at("max(0.5, sqrt(x))", -1.0), 0.0f);
    EXPECT_EQ(at("5*x", 1.0), 1.0f);
    EXPECT_EQ(at("5*x", -1.0), -1.0f);
}

TEST(ShapeFormula, AMistakeIsAnsweredInPlainWords) {
    const std::pair<const char*, const char*> cases[] = {
        {"sin(3*pi*x", "A bracket is still open"},
        {"(", "A bracket is still open"},
        {"min(x, ", "A bracket is still open"},
        {"x)", "There is a closing bracket too many"},
        {")", "There is a closing bracket too many"},
        {"()", "There is nothing between the brackets"},
        {"x*", "Something is missing after *"},
        {"x*/2", "Something is missing after *"},
        {"*x", "Something is missing before *"},
        {"2x", "Something is missing before x: use * to multiply"},
        {"x(2)", "Something is missing before (: use * to multiply"},
        {"sin", "sin needs brackets: sin(x)"},
        {"sin x", "sin needs brackets: sin(x)"},
        {"sin()", "sin needs a value: sin(x)"},
        {"min(x)", "min needs two values: min(x, 0)"},
        {"min(x,1,2)", "min takes two values: min(x, 0)"},
        {"sin(x,1)", "sin takes one value: sin(x)"},
        {"0,5*x", "A comma only goes inside min( , ) and max( , ); write decimals with a point"},
        {"foo(x)", "\"foo\" is not a known name: try x, pi or sin(x)"},
        {"1.2.3", "\"1.2.3\" is not a number"},
        {"x$", "\"$\" can't be used here"},
        {"w", "w only works in a wavetable: use x here"},
    };
    for (const auto& [text, expected] : cases)
        EXPECT_EQ(problemWith(text), juce::String(expected)) << text;
}

TEST(ShapeFormula, EmptyTextIsNeitherAFormulaNorAMistake) {
    for (const char* text : {"", "   "}) {
        const auto parsed = ShapeFormula::parse(text);
        EXPECT_FALSE(parsed.formula.has_value());
        EXPECT_TRUE(parsed.problem.isEmpty());
    }
}

TEST(ShapeFormula, LengthAndDepthAreLimited) {
    const auto longest = juce::String::repeatedString("x+", ShapeFormula::kMaxLength / 2 - 1) + "xx";
    EXPECT_EQ(longest.length(), ShapeFormula::kMaxLength);
    EXPECT_EQ(problemWith(longest + "x"), "This formula is too long: use at most 50,000 characters");

    const auto nested = [](int levels) {
        return juce::String::repeatedString("(", levels) + "x" + juce::String::repeatedString(")", levels);
    };
    EXPECT_NEAR(at(nested(ShapeFormula::kMaxDepth - 1), 0.5), 0.5, 1e-6);
    for (const auto& deep : {nested(ShapeFormula::kMaxDepth), juce::String::repeatedString("-", 199) + "x",
                             juce::String::repeatedString("x^", 99) + "x"})
        EXPECT_TRUE(problemWith(deep).startsWith("Too many brackets")) << deep;
}

// What a formula made by a program looks like: one flat sum, far longer than any nesting the limit is about.
TEST(ShapeFormula, ASumOfThousandsOfTermsIsNotDeep) {
    const auto text = synth::test::longFormula(ShapeFormula::kMaxLength);
    EXPECT_GT(text.length(), ShapeFormula::kMaxLength - 100);
    const auto parsed = ShapeFormula::parse(text);
    ASSERT_TRUE(parsed.formula.has_value()) << parsed.problem;
    EXPECT_EQ(parsed.formula->getText(), text);
    EXPECT_NEAR(at(juce::String::repeatedString("x-x+", 2000) + "x", 0.25), 0.25, 1e-6);
}

TEST(ShapeFormula, LineBreaksAndTabsAreSpaces) { EXPECT_NEAR(at("x\r\n*\t0.5\n+\r0.1", 0.4), 0.3, 1e-6); }

TEST(ShapeFormula, AMessageQuotesOnlyTheStartOfALongWord) {
    const auto problem = problemWith(juce::String::repeatedString("abc", 3000));
    EXPECT_EQ(problem, "\"abcabcabcabcabca...\" is not a known name: try x, pi or sin(x)");
}

// The deepest formula the limits allow keeps the most values waiting; the answer must still be the right one.
TEST(ShapeFormula, TheDeepestFormulaStillFitsTheStack) {
    juce::String text = "x";
    for (int i = 0; i < 12; ++i)
        text = "0+1*min(9," + text + ")";
    EXPECT_NEAR(at(text, 0.4), 0.4, 1e-6);
}

TEST(ShapeFormula, WIsKnownToBeUsedOnlyWhenItIs) {
    using V = ShapeFormula::Variables;
    EXPECT_TRUE(ShapeFormula::parse("sin(pi*x*(1+4*w))", V::xAndW).formula->usesW());
    EXPECT_FALSE(ShapeFormula::parse("sin(pi*x)", V::xAndW).formula->usesW());
}

TEST(ShapeFormula, TheCurveFollowsTheFormulaWithFewPoints) {
    const auto wave = waveOf("sin(3*pi*x)*x");
    EXPECT_LT(wave.points.size(), 80u);
    for (int k = 0; k <= 1000; ++k) {
        const double phase = k / 1000.0;
        const double x = -1.0 + 2.0 * phase;
        const double expected = 0.5 + 0.5 * std::sin(3.0 * juce::MathConstants<double>::pi * x) * x;
        if (k < 1000)
            EXPECT_NEAR(wave.evaluate((float)phase), expected, 0.008) << "at " << x;
    }
}

TEST(ShapeFormula, TheCurveEndsOnTheFormulasOwnLastValue) {
    const auto ramp = waveOf("x");
    ASSERT_EQ(ramp.points.size(), 2u) << "a straight line is its two ends";
    EXPECT_FLOAT_EQ(ramp.points.front().y, 0.0f);
    EXPECT_FLOAT_EQ(ramp.points.back().y, 1.0f);
    EXPECT_FLOAT_EQ(ramp.points.back().x, 1.0f);

    const auto flat = waveOf("0");
    ASSERT_EQ(flat.points.size(), 2u);
    EXPECT_FLOAT_EQ(flat.points[0].y, 0.5f);
}

TEST(ShapeFormula, ABusyFormulaStaysWithinThePointLimitAndRoundTrips) {
    const auto wave = waveOf("sin(400*x)*cos(333*x)");
    EXPECT_LE((int)wave.points.size(), LfoCustomWave::kMaxPoints);
    EXPECT_TRUE(LfoCustomWave::fromVar(wave.toVar()) == wave);
}
