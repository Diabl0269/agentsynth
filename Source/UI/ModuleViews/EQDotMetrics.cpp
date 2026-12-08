// EQDotMetrics.cpp -- the one size factor of the EQ curve's dots, hit test, readout and text.
//
// The window's factor is a floor plus a growth. The floor is what the card looks like now (its on-screen scale, the
// canvas zoom, and never below 1), so a window opened to see better never shows less. The growth follows the square
// root of the curve's area, so widening or heightening the window both count, and is added to the floor rather than
// compared with it: a max() would leave the dots unmoved by a resize until the growth overtook the zoom.

#include "EQDotMetrics.h"

#include "EQCurveComponent.h"
#include <algorithm>
#include <cmath>
#include <vector>

namespace synth::ui {

namespace {
std::vector<const EQCurveComponent*>& liveCurves() {
    static std::vector<const EQCurveComponent*> curves;
    return curves;
}
} // namespace

float eqWindowDotScale(juce::Rectangle<int> curveSize, float cardScale) noexcept {
    const float area = (float)juce::jmax(0, curveSize.getWidth()) * (float)juce::jmax(0, curveSize.getHeight());
    const float relative = std::sqrt(area / (kEqDotRefWidth * kEqDotRefHeight));
    const float growth = juce::jlimit(0.0f, kEqDotMaxGrowth, kEqDotGrowthRate * (relative - 1.0f));
    return std::max(1.0f, cardScale) + growth;
}

void registerEqCurve(const EQCurveComponent& curve) { liveCurves().push_back(&curve); }

void unregisterEqCurve(const EQCurveComponent& curve) {
    auto& curves = liveCurves();
    curves.erase(std::remove(curves.begin(), curves.end(), &curve), curves.end());
}

} // namespace synth::ui

// The card curves of the same module are the ones that do not scale with a window. Their on-screen scale is every
// transform above them (the canvas zoom), less the desktop's own scale factor, which both views share.
float EQCurveComponent::dotScale() const {
    if (!scalesWithWindow_)
        return 1.0f;
    const float desktop = juce::Desktop::getInstance().getGlobalScaleFactor();
    float cardScale = 1.0f;
    for (const auto* other : synth::ui::liveCurves())
        if (!other->scalesWithWindow_ && &other->eqModule == &eqModule)
            cardScale = std::max(cardScale, juce::Component::getApproximateScaleFactorForComponent(other) / desktop);
    return synth::ui::eqWindowDotScale(getLocalBounds(), cardScale);
}
