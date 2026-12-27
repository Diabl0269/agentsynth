#include "DrawnFormula.h"
#include "FewPoints.h"
#include "FormulaFromWave.h"
#include <cmath>

namespace synth::shapes {

namespace {

constexpr float kExact = 0.005f; // of the height: closer than the eye tells on any of the pictures

LfoCustomWave flatWave() {
    LfoCustomWave wave;
    wave.points = {{0.0f, 0.5f, 0.0f}, {1.0f, 0.5f, 0.0f}};
    return wave;
}

} // namespace

LfoCustomWave withFewPoints(const LfoCustomWave& wave, int maxPoints) {
    if ((int)wave.points.size() <= 12)
        return wave;
    for (const float tolerance : {0.004f, 0.01f})
        if (auto points = fewPoints(wave.asStraightLines().points, tolerance, maxPoints)) {
            LfoCustomWave few;
            few.points = std::move(*points);
            few.sanitise();
            return few;
        }
    return wave;
}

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
        picture_ = withFewPoints(waveFromFormula(*formula_, pictureW_));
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
        picture_ = withFewPoints(waveFromFormula(*formula_, w));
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
