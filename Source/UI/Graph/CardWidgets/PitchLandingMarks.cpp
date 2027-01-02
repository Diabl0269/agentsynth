#include "UI/Graph/CardWidgets/PitchLandingMarks.h"
#include "UI/Graph/ModuleComponent/ModRingPaint.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"

namespace synth::ui {

namespace {
constexpr double kFadeMs = 110.0;
constexpr float kLine = 1.5f;
} // namespace

PitchLandingMarks::PitchLandingMarks(juce::Slider& knob)
    : knob_(&knob) {
    setInterceptsMouseClicks(false, false);
    setAccessible(false);
    knob.addComponentListener(this);
    if (auto* parent = knob.getParentComponent())
        parent->addChildComponent(this);
    toBehind(&knob);
    follow();
}

PitchLandingMarks::~PitchLandingMarks() {
    if (knob_ != nullptr)
        knob_->removeComponentListener(this);
}

void PitchLandingMarks::setShown(bool shown) {
    const bool first = !seeded_;
    seeded_ = true;
    if (!first && shown == shown_)
        return;
    shown_ = shown;
    const float from = strength_;
    const float to = shown ? 1.0f : 0.0f;
    follow();
    const double ms = motionMs(kFadeMs, 0.0);
    if (first || ms <= 0.0 || !FadeVisibility::canAnimateIn(getParentComponent())) {
        fade_.stop(vblank_);
        strength_ = to;
        follow();
        repaint();
        return;
    }
    fade_.start(
        vblank_, ms, easeOutCubic,
        [this, from, to](float t) {
            strength_ = lerp(from, to, t);
            repaint();
        },
        [this] { follow(); });
}

void PitchLandingMarks::follow() {
    if (knob_ == nullptr)
        return;
    setBounds(knob_->getBounds());
    setVisible(knob_->isVisible() && (shown_ || strength_ > 0.0f));
}

void PitchLandingMarks::componentMovedOrResized(juce::Component&, bool, bool) { follow(); }
void PitchLandingMarks::componentVisibilityChanged(juce::Component&) { follow(); }
void PitchLandingMarks::componentBeingDeleted(juce::Component& component) {
    component.removeComponentListener(this);
    knob_ = nullptr;
    setVisible(false);
}

// The dashes run over the knob's own travel, at the radius of the modulation ring, so a moving ring runs along them.
void PitchLandingMarks::paint(juce::Graphics& g) {
    if (knob_ == nullptr || strength_ <= 0.0f)
        return;
    const auto area = getLocalBounds().toFloat();
    const float radius = ::detail::modRingRadiusFor(area);
    if (radius <= 0.0f)
        return;
    const auto centre = ::detail::modRingCentreFor(*knob_, area);
    const auto travel = knob_->getRotaryParameters();
    juce::Path arc;
    arc.addCentredArc(centre.x, centre.y, radius, radius, 0.0f, travel.startAngleRadians, travel.endAngleRadians, true);
    const float dashes[] = {2.0f, 5.0f};
    juce::Path dashed;
    juce::PathStrokeType(kLine, juce::PathStrokeType::curved, juce::PathStrokeType::rounded)
        .createDashedStroke(dashed, arc, dashes, 2);
    g.setColour(synth::theme::themeOf(*this).colors.modWire.withMultipliedAlpha(strength_));
    g.fillPath(dashed);
}

} // namespace synth::ui
