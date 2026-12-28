#include "DrawnFormula.h"
#include "FewPoints.h"
#include "FormulaFromWave.h"
#include "ShapeFormulaGrid.h"
#include <algorithm>
#include <cmath>

namespace synth::shapes {

namespace {

constexpr float kExact = 0.005f; // of the height: closer than the eye tells on any of the pictures

LfoCustomWave flatWave() {
    LfoCustomWave wave;
    wave.points = {{0.0f, 0.5f, 0.0f}, {1.0f, 0.5f, 0.0f}};
    return wave;
}

// waveFromFormula's own points are joined by straight lines, which read as corners on a curve; the formula's values
// between them show the curve itself. Its steps and jumps, already on neighbouring samples, stay as they are.
std::vector<LfoCustomWave::Point> denseLine(const ShapeFormula& formula, double w, const LfoCustomWave& wave) {
    constexpr float kSamplesPerWidth = 512.0f;
    std::vector<double> xs;
    for (size_t i = 0; i < wave.points.size(); ++i) {
        const float from = wave.points[i].x;
        const float width = i + 1 < wave.points.size() ? wave.points[i + 1].x - from : 0.0f;
        const int parts = std::max(1, (int)(width * kSamplesPerWidth));
        for (int k = 0; k < parts; ++k)
            xs.push_back(2.0 * (double)(from + width * (float)k / (float)parts) - 1.0);
    }
    const auto values = ShapeFormulaGrid(formula).evaluate(xs, {w});
    std::vector<LfoCustomWave::Point> line;
    for (size_t i = 0; i < xs.size(); ++i)
        line.push_back({(float)(0.5 + 0.5 * xs[i]), 0.5f + 0.5f * values[i], 0.0f});
    return line;
}

// The points a person would draw the formula with; the plain ones where that takes no fewer.
LfoCustomWave pictureOf(const ShapeFormula& formula, double w) {
    constexpr int kMostPoints = 64;
    auto wave = waveFromFormula(formula, w);
    const auto line = denseLine(formula, w, wave);
    for (const float tolerance : {0.004f, 0.01f})
        if (auto points = fewPoints(line, tolerance, kMostPoints); points && points->size() < wave.points.size()) {
            wave.points = std::move(*points);
            wave.sanitise();
            break;
        }
    return wave;
}

} // namespace

DrawnFormula::DrawnFormula(ShapeFormula::Variables variables, double pictureW)
    : variables_(variables)
    , pictureW_(pictureW)
    , picture_(flatWave()) {}

void DrawnFormula::type(const juce::String& text) {
    text_ = text;
    drawn_ = false;
    auto parsed = ShapeFormula::parse(text, variables_);
    formula_ = std::move(parsed.formula);
    problem_ = parsed.problem;
    if (formula_.has_value())
        picture_ = pictureOf(*formula_, pictureW_);
    else if (problem_.isEmpty())
        picture_ = flatWave();
}

void DrawnFormula::draw(LfoCustomWave wave) {
    wave.sanitise();
    auto fitted = formulaFromWave(wave);
    picture_ = std::move(wave);
    text_ = std::move(fitted.text);
    miss_ = fitted.miss;
    problem_.clear();
    formula_.reset();
    drawn_ = true;
}

void DrawnFormula::setPictureW(double w) {
    pictureW_ = w;
    if (formula_.has_value())
        picture_ = pictureOf(*formula_, w);
}

LfoCustomWave DrawnFormula::getWave() const {
    return formula_.has_value() ? waveFromFormula(*formula_, pictureW_) : picture_;
}

juce::String DrawnFormula::getMatchText() const {
    if (!drawn_)
        return {};
    if (miss_ <= kExact)
        return "Matches your drawing";
    return "Within " + juce::String((int)std::ceil(miss_ * 100.0f - 0.001f)) + " % of your drawing";
}

} // namespace synth::shapes
