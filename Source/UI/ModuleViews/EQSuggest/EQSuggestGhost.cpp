#include "EQSuggestGhost.h"
#include "Modules/FX/ParametricEQModule.h"
#include "UI/Layout/CentredLabel.h"
#include "UI/Layout/UIAnimation.h"
#include "UI/ModuleViews/EQCurveComponent.h"
#include "UI/ModuleViews/FrequencyFineGrid.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

namespace {
constexpr double kReducedMs = 80.0;
constexpr float kBeforeAlpha = 0.45f;
constexpr int kCurvePoints = 256;

bool ramp(float& value, float target, float step) {
    if (value == target)
        return false;
    value = value < target ? std::min(target, value + step) : std::max(target, value - step);
    return true;
}

float eased(float t) { return easeInOutCubic(juce::jlimit(0.0f, 1.0f, t)); }

float magnitudeOf(const synth::eq::EqSuggestedBand& band, float hz) {
    return ParametricEQModule::bandMagnitudeDb(band.type, band.freqHz, band.gainDb, band.q, hz);
}
} // namespace

void EQSuggestGhost::show(const std::vector<Band>& bands) {
    if (landing_ || target_ == 0.0f) { // a new one: nothing of the last is kept
        *this = {};
        landing_ = false;
    }
    target_ = 1.0f;
    for (const auto& [band, slot] : bands) {
        const auto known = std::find_if(dots_.begin(), dots_.end(), [&b = band](const Dot& d) { return d.band == b; });
        auto& dot = known != dots_.end() ? *known : dots_.emplace_back(Dot{band, slot, alpha_ > 0.0f ? 0.0f : 1.0f});
        dot.shareTarget = slot >= 0 ? 1.0f : 0.0f;
        if (slot >= 0)
            dot.slot = slot;
        if (alpha_ == 0.0f)
            dot.share = dot.shareTarget;
    }
}

void EQSuggestGhost::leave() {
    if (!landing_)
        target_ = 0.0f;
}

void EQSuggestGhost::land(Curve before) {
    if (dots_.empty())
        return;
    landing_ = true;
    before_ = std::move(before);
    target_ = 0.0f;
}

void EQSuggestGhost::setAmount(float amount, bool atOnce) {
    amountTarget_ = amount;
    if (atOnce)
        amount_ = amount;
}

bool EQSuggestGhost::step(double dtMs, bool animate, bool plain) {
    if (dots_.empty())
        return false;
    const float move = animate ? (float)(dtMs / kEaseMs) : 1.0f;
    const float fade = animate ? move : plain ? 1.0f : (float)(dtMs / kReducedMs);
    bool changed = ramp(alpha_, target_, fade);
    // Without motion it does not travel: it fades where it is.
    changed = ramp(shape_, landing_ || (!animate && target_ == 0.0f) ? shape_ : target_, move) || changed;
    changed = ramp(landed_, landing_ ? 1.0f : 0.0f, move) || changed;
    changed = ramp(amount_, amountTarget_, move) || changed;
    changed = ramp(heard_, heardTarget_, fade) || changed;
    for (auto& dot : dots_)
        changed = ramp(dot.share, dot.shareTarget, move) || changed;
    if (target_ == 0.0f && alpha_ <= 0.0f) {
        *this = {};
        return true;
    }
    return changed;
}

bool EQSuggestGhost::isSettled() const {
    return dots_.empty() ||
           (alpha_ == target_ && target_ == 1.0f && shape_ == 1.0f && amount_ == amountTarget_ &&
            heard_ == heardTarget_ &&
            std::all_of(dots_.begin(), dots_.end(), [](const auto& dot) { return dot.share == dot.shareTarget; }));
}

float EQSuggestGhost::presence() const noexcept { return dots_.empty() ? 0.0f : alpha_; }

float EQSuggestGhost::grown() const { return eased(shape_) * amount_; }

float EQSuggestGhost::addedDb(float hz) const {
    float db = 0.0f;
    for (const auto& dot : dots_)
        db += eased(dot.share) * magnitudeOf(dot.band, hz);
    return db * grown();
}

juce::Point<float> EQSuggestGhost::centreOf(const Dot& dot, float w, float h, const Curve& users) const {
    const auto& base = landing_ ? before_ : users;
    const float onCurve = base(dot.band.freqHz) + addedDb(dot.band.freqHz);
    const float asBand = dot.band.gainDb * amount_; // where the real dot stands
    return {FrequencyGrid::freqToX(dot.band.freqHz, w),
            EQCurveComponent::dbToYStatic(onCurve + (asBand - onCurve) * eased(landed_), h)};
}

std::vector<juce::Point<float>> EQSuggestGhost::dotCentres(float w, float h, const Curve& users) const {
    std::vector<juce::Point<float>> centres;
    for (const auto& dot : dots_)
        if (dot.shareTarget > 0.0f)
            centres.push_back(centreOf(dot, w, h, users));
    return centres;
}

void EQSuggestGhost::paint(juce::Graphics& g, float w, float h, const Curve& users, const synth::theme::Colors& colors,
                           float dotScale) const {
    if (dots_.empty() || alpha_ <= 0.0f)
        return;
    const auto& base = landing_ ? before_ : users;
    const float alpha = alpha_ * (kBeforeAlpha + (1.0f - kBeforeAlpha) * heard_);

    juce::Path curve;
    for (const double place : zoomedSamples(kCurvePoints, w, g.getClipBounds().toFloat().getHorizontalRange())) {
        const float hz = FrequencyGrid::xToFreq((float)place, 1.0f);
        const juce::Point<float> at((float)place * w, EQCurveComponent::dbToYStatic(base(hz) + addedDb(hz), h));
        if (place <= 0.0)
            curve.startNewSubPath(at);
        else
            curve.lineTo(at);
    }
    const float curveDash[] = {6.0f, 5.0f};
    juce::Path dashed;
    juce::PathStrokeType(2.0f).createDashedStroke(dashed, curve, curveDash, 2);
    g.setColour(colors.textPrimary.withMultipliedAlpha(alpha));
    g.fillPath(dashed);

    for (const auto& dot : dots_) {
        const float there = alpha * dot.share;
        if (there <= 0.0f)
            continue;
        const float radius =
            EQCurveComponent::kHandleRadius * (0.35f + 0.65f * eased(shape_) * eased(dot.share)) * dotScale;
        const auto wanted = centreOf(dot, w, h, users);
        const juce::Point<float> at(juce::jlimit(radius + 1.0f, std::max(radius + 1.0f, w - radius - 1.0f), wanted.x),
                                    juce::jlimit(radius + 1.0f, std::max(radius + 1.0f, h - radius - 1.0f), wanted.y));
        const auto disc = juce::Rectangle<float>(2.0f * radius, 2.0f * radius).withCentre(at);
        g.setColour(colors.bg1.withMultipliedAlpha(there));
        g.fillEllipse(disc);
        juce::Path ring;
        ring.addEllipse(disc);
        const float ringDash[] = {3.0f * dotScale, 2.5f * dotScale};
        juce::Path ringDashes;
        juce::PathStrokeType(1.5f * dotScale).createDashedStroke(ringDashes, ring, ringDash, 2);
        g.setColour(colors.textPrimary.withMultipliedAlpha(there));
        g.fillPath(ringDashes);
        drawLabelCentredOn(g, juce::String(dot.slot + 1), juce::Font(EQCurveComponent::kDotNumberPt * dotScale), at);
    }
}

} // namespace synth::ui
