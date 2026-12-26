// A formula worked out at many points at once gives exactly what working out one point at a time gives, whatever its
// parts depend on.
#include "LongFormula.h"
#include "Modules/Shapes/ShapeFormulaGrid.h"
#include <gtest/gtest.h>

using synth::shapes::ShapeFormula;
using synth::shapes::ShapeFormulaGrid;

namespace {

ShapeFormula formulaOf(const juce::String& text) {
    const auto parsed = ShapeFormula::parse(text, ShapeFormula::Variables::xAndW);
    EXPECT_TRUE(parsed.formula.has_value()) << text << ": " << parsed.problem;
    return *parsed.formula;
}

std::vector<double> steps(double from, double to, int count) {
    std::vector<double> values;
    for (int i = 0; i < count; ++i)
        values.push_back(from + (to - from) * i / (count - 1));
    return values;
}

} // namespace

TEST(ShapeFormulaGrid, EveryPointIsTheValueOfEvaluate) {
    const auto xs = steps(-1.0, 1.0, 150); // two whole blocks and a part of one
    const auto ws = steps(0.0, 1.0, 5);
    const juce::String texts[] = {
        "0.5",
        "x",
        "w",
        "-x",
        "2^-1*3-1",
        "x*w",
        "w-x",
        "x-w-0.25",
        "sin(pi*x*(1+4*w))",
        "sin(pi*x)*(1-w)+sin(7*pi*x)*w",
        "floor(sin(pi*x)*(18+382*(1-w)^4)+.5)/(18+382*(1-w)^4)",
        "min(x,w)-max(0.1,x)+min(w,0.5)",
        "tan(x)*cos(w)+exp(-w)*abs(x)-sqrt(x+1)/4+sign(x-w)*log(w+1)",
        "log(x)+min(log(x),w)", // not a number below 0
        "1/(x-x)+w",            // endless
        "x^w^2-(-w)^x",
        synth::test::longFormula(3000),
        synth::test::longFormula(3000, true),
        synth::test::longMorphingFormula(3000),
        "(" + synth::test::longFormula(1500) + ")*(1-w)+w*(" + synth::test::longFormula(1500, false, 2) + ")",
    };
    for (const auto& text : texts) {
        const auto formula = formulaOf(text);
        const auto values = ShapeFormulaGrid(formula).evaluate(xs, ws);
        ASSERT_EQ(values.size(), xs.size() * ws.size());
        for (size_t f = 0; f < ws.size(); ++f)
            for (size_t i = 0; i < xs.size(); ++i)
                ASSERT_EQ(values[f * xs.size() + i], formula.evaluate(xs[i], ws[f]))
                    << text.substring(0, 80) << " at x " << xs[i] << ", w " << ws[f];
    }
}

TEST(ShapeFormulaGrid, TheDeepestFormulaFitsItsStacks) {
    juce::String text = "x+w";
    for (int i = 0; i < 11; ++i)
        text = "0+1*min(9," + text + ")";
    EXPECT_EQ(ShapeFormulaGrid(formulaOf(text)).evaluate({0.25}, {0.5}), std::vector<float>{0.75f});
}

// The whole of a long sum costs the same for 32 frames as for one, unless w is in every term.
TEST(ShapeFormulaGrid, WhatDoesNotUseWIsWorkedOutOnce) {
    const auto sum = synth::test::longFormula(5000);
    const auto alone = ShapeFormulaGrid(formulaOf(sum)).work(2048, 32);
    const auto fadedIn = ShapeFormulaGrid(formulaOf("w*(" + sum + ")")).work(2048, 32);
    const auto morphing = ShapeFormulaGrid(formulaOf(synth::test::longMorphingFormula(5000))).work(2048, 32);
    EXPECT_LT(morphing, 1.1 * alone);
    const auto everywhere = ShapeFormulaGrid(formulaOf(synth::test::longFormula(5000, true))).work(2048, 32);
    EXPECT_LT(fadedIn, 1.1 * alone);
    EXPECT_GT(everywhere, 10.0 * alone);
}

TEST(ShapeFormulaGrid, ACancelledOneGivesNothing) {
    const std::atomic<bool> cancelled{true};
    EXPECT_TRUE(ShapeFormulaGrid(formulaOf("x")).evaluate({0.0, 0.5}, {0.0}, &cancelled).empty());
}
