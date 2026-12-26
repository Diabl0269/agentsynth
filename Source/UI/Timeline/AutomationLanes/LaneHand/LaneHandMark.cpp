// Concern: the mark an automation lane wears while a hand has its knob -- how strong it is, and the dashed line.
#include "UI/Timeline/AutomationLanes/LaneHand/LaneHandMark.h"

#include "TestMode/TestModeStateProvider.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include "UI/Timeline/AutomationLaneEditor.h"
#include "UI/Timeline/AutomationLanes/LaneHeaderParts/LaneControls.h"
#include <cmath>

namespace synth::ui {

using HandPhase = synth::HandOnLane::Phase;

LaneHandLine::LaneHandLine() {
    setComponentID("laneHandLine");
    setInterceptsMouseClicks(false, false);
    setAccessible(false);
    setVisible(false);
}

// Only the strip around the line is ever repainted, so a moving hand never redraws the curve under it.
void LaneHandLine::place(AutomationLaneEditor* editor, double value, float amount) {
    if (editor == nullptr || amount <= 0.0f) {
        amount_ = 0.0f;
        setVisible(false);
        return;
    }
    if (getParentComponent() != editor)
        editor->addChildComponent(this);
    const float y = (float)editor->valueToY(value);
    const int top = (int)std::floor(y) - kStripHeight / 2;
    const float lineY = y - (float)top;
    if (lineY != lineY_ || amount != amount_)
        repaint();
    lineY_ = lineY;
    amount_ = amount;
    setBounds(0, top, editor->getWidth(), kStripHeight);
    setVisible(true);
}

void LaneHandLine::paint(juce::Graphics& g) {
    constexpr float kDash[] = {3.0f, 3.0f};
    g.setColour(laneHandColour(synth::theme::themeOf(*this)).withMultipliedAlpha(amount_));
    g.drawDashedLine({0.0f, lineY_, (float)getWidth(), lineY_}, kDash, 2, 1.3f);
}

LaneHandMark::LaneHandMark(juce::Component& owner)
    : owner_(owner)
    , updater_(&owner) {
    synth::testmode::setStateProvider(line_, [this](juce::DynamicObject& into) {
        constexpr const char* kPhases[] = {"none", "held", "waiting", "gliding"};
        into.setProperty("phase", kPhases[static_cast<int>(hand_.phase)]);
        into.setProperty("amount", amount_);
        into.setProperty("value", hand_.value);
    });
}

LaneHandMark::~LaneHandMark() { driver_.stop(updater_); }

void LaneHandMark::update(const synth::HandOnLane& hand, AutomationLaneEditor* editor) {
    const auto was = hand_.phase;
    const double lastValue = hand_.value;
    hand_ = hand;
    if (hand.phase != HandPhase::None)
        landed_ = false;
    else if (was == HandPhase::Gliding)
        landed_ = true;
    // A line fading out after a glide is on the lane's value, whichever part of the glide was drawn last; after a stop
    // it stays where the hand was.
    if (hand.phase == HandPhase::None && !(landed_ && hand.valueKnown))
        hand_.value = lastValue;
    editor_ = editor;
    if (hand.phase == HandPhase::Gliding) {
        // The sound is on its way back: the mark goes down with it, on the glide's own clock.
        if (was != HandPhase::Gliding) {
            driver_.stop(updater_);
            glideFrom_ = amount_;
        }
        target_ = 0.0f;
        amount_ = prefersReducedMotion() ? 0.0f : glideFrom_ * juce::jlimit(0.0f, 1.0f, hand.glideLeft);
    } else {
        fadeTo(hand.phase == HandPhase::None ? 0.0f : 1.0f);
    }
    placeLine();
}

void LaneHandMark::fadeTo(float target) {
    if (target == target_ && (driver_.isRunning() || amount_ == target))
        return;
    target_ = target;
    driver_.stop(updater_);
    if (prefersReducedMotion() || !FadeVisibility::canAnimateIn(&owner_)) {
        amount_ = target;
        return;
    }
    from_ = amount_;
    driver_.start(
        updater_, target > 0.0f ? FadeVisibility::kFadeInMs : FadeVisibility::kFadeOutMs, [](float t) { return t; },
        [this](float t) { frame(t); }, [this] { frame(1.0f); });
}

void LaneHandMark::frame(float t) {
    amount_ = from_ + (target_ - from_) * t;
    placeLine();
    if (onFrame)
        onFrame();
}

void LaneHandMark::placeLine() {
    line_.place(static_cast<AutomationLaneEditor*>(editor_.getComponent()), hand_.value, amount_);
}

void LaneHandMark::stepForTest(float t) {
    if (!driver_.isRunning())
        return;
    if (t >= 1.0f)
        driver_.stop(updater_);
    frame(t);
}

} // namespace synth::ui
