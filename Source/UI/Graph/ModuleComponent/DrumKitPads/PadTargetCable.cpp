// PadTargetCable.cpp -- see PadTargetCable.h.
#include "UI/Graph/ModuleComponent/DrumKitPads/PadTargetCable.h"

#include "UI/Layout/CableCurve.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
// Room round the wire's curve for its width and its glow.
constexpr float kWireMargin = 16.0f;
} // namespace

PadTargetCable::PadTargetCable() {
    setComponentID("padTargetCable");
    setInterceptsMouseClicks(false, false);
    setAccessible(false); // the pad's own name already says what it plays
    setVisible(false);
}

PadTargetCable::~PadTargetCable() {
    driver_.stop(updater_);
    watch(false);
}

void PadTargetCable::watch(bool on) {
    for (auto* c : {source_.getComponent(), sourceCard_.getComponent(), target_.getComponent()}) {
        if (c == nullptr)
            continue;
        c->removeComponentListener(this);
        if (on)
            c->addComponentListener(this);
    }
}

bool PadTargetCable::canAnimate() const {
    auto* canvas = getParentComponent();
    return !animationsOff() && (forceMotion_ || (canvas != nullptr && canvas->isShowing()));
}

void PadTargetCable::connect(Source source, juce::Component& target, juce::Colour colour) {
    auto* canvas = target.getParentComponent();
    if (canvas == nullptr || source.component == nullptr)
        return release();
    const bool sameEnds = source_ == source.component && target_ == &target && area_ == source.area;
    if (wanted_ && sameEnds && getParentComponent() == canvas) {
        // Called every tick: nothing is redrawn unless an end or the colour moved.
        if (colour_ != colour) {
            colour_ = colour;
            repaintWire();
        }
        return follow();
    }
    // Pointed at again while it was still pulling back: draw out from where it has got, not from the pad.
    const float resume = !wanted_ && sameEnds && motion_.isLive() ? reached() : 0.0f;
    const float resumeAlpha = resume > 0.0f ? drawnAlpha() : 0.0f;
    watch(false);
    source_ = source.component;
    sourceCard_ = source.card;
    target_ = &target;
    area_ = source.area;
    colour_ = colour;
    watch(true);
    if (getParentComponent() != canvas)
        canvas->addChildComponent(this);
    wanted_ = true;
    floorAlpha_ = resumeAlpha;
    motion_.finish();
    follow();
    toFront(false);
    setVisible(true);
    if (canAnimate() && motion_.arm({}, {cable_}, {/*growAdded=*/true, prefersReducedMotion()})) {
        // The draw eases out (1 - (1 - t)^3), so this is the moment it reaches `resume` of the way.
        const double from =
            prefersReducedMotion() ? 0.0 : motion_.durationMs() * (1.0 - std::cbrt(1.0 - (double)resume));
        start(from);
    }
    repaintWire();
}

void PadTargetCable::release() {
    if (!wanted_)
        return;
    const auto drawn = drawnCable(); // from as far as it has got, so a pull-back mid-draw never jumps out first
    wanted_ = false;
    floorAlpha_ = 0.0f;
    watch(false);
    motion_.finish();
    if (!canAnimate())
        return settle();
    motion_.arm({drawn}, {}, {/*growAdded=*/false, prefersReducedMotion()});
    start();
}

void PadTargetCable::start(double fromMs) {
    motion_.applyAtMs(fromMs);
    const double totalMs = motion_.totalMs();
    driver_.start(
        updater_, juce::jmax(1.0, totalMs - fromMs), [](float t) { return t; },
        [this, fromMs, totalMs](float t) {
            motion_.applyAtMs(fromMs + (double)t * (totalMs - fromMs));
            repaintWire();
        },
        [this] { settle(); });
    repaintWire();
}

void PadTargetCable::settle() {
    motion_.finish();
    repaintWire();
    if (!wanted_)
        setVisible(false);
}

void PadTargetCable::applyAtMsForTest(double ms) {
    driver_.stop(updater_);
    if (ms >= motion_.totalMs())
        return settle();
    motion_.applyAtMs(ms);
    repaintWire();
}

// The pad's right side to the card's left side, as an output jack wires to an input jack.
void PadTargetCable::follow() {
    auto* canvas = getParentComponent();
    if (!wanted_ || canvas == nullptr || source_ == nullptr || target_ == nullptr)
        return;
    setBounds(canvas->getLocalBounds()); // the whole canvas, which grows with the patch: no bend is ever cut off
    const auto from = canvas->getLocalArea(source_, area_).toFloat();
    const auto to = target_->getBounds().toFloat();
    const juce::Point<float> p1{from.getRight(), from.getCentreY()}, p2{to.getX(), to.getCentreY()};
    if (p1 == cable_.p1 && p2 == cable_.p2)
        return;
    cable_.p1 = p1;
    cable_.p2 = p2;
    repaintWire();
}

// Where the wire was and where it is now; the canvas under the rest of this component is never redrawn for it.
void PadTargetCable::repaintWire() {
    const auto wire = drawnCable();
    const auto now = makeCablePath(wire.p1, wire.p2).getBounds().expanded(kWireMargin).getSmallestIntegerContainer();
    repaint(now.getUnion(painted_));
    painted_ = now;
}

float PadTargetCable::reached() const {
    const float whole = cable_.p1.getDistanceFrom(cable_.p2);
    const auto wire = drawnCable();
    return whole > 0.0f ? juce::jlimit(0.0f, 1.0f, wire.p1.getDistanceFrom(wire.p2) / whole) : 0.0f;
}

void PadTargetCable::componentBeingDeleted(juce::Component&) {
    watch(false);
    wanted_ = false;
    driver_.stop(updater_);
    motion_.finish();
    setVisible(false);
}

CableRetractAnimator::VisibleCable PadTargetCable::drawnCable() const {
    if (wanted_)
        return motion_.isLive() ? motion_.grown(cable_) : cable_;
    const auto ghosts = motion_.ghosts();
    if (!ghosts.empty())
        return ghosts.front();
    auto none = cable_;
    none.p2 = none.p1;
    return none;
}

float PadTargetCable::drawnAlpha() const {
    if (wanted_)
        return motion_.isLive() ? juce::jmax(floorAlpha_, motion_.growOpacity()) : 1.0f;
    return motion_.isLive() ? motion_.opacity() : 0.0f;
}

void PadTargetCable::paint(juce::Graphics& g) {
    const float alpha = drawnAlpha();
    if (alpha <= 0.0f)
        return;
    const auto wire = drawnCable();
    const auto p1 = wire.p1;
    const auto p2 = wire.p2;
    const auto path = makeCablePath(p1, p2);
    const auto colour = colour_.withMultipliedAlpha(alpha);
    if (auto* lf = dynamic_cast<synth::theme::AppLookAndFeel*>(&getLookAndFeel())) {
        lf->drawConnectionWire(g, p1, p2, path, colour, /*isModulation=*/false, /*activity=*/0.0f, /*hovered=*/false);
        return;
    }
    g.setColour(colour);
    g.strokePath(path, juce::PathStrokeType(2.5f, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void PadTargetCables::connect(PadTargetCable::Source source, juce::Component* target, juce::Colour colour) {
    if (target == nullptr) {
        cables_[live_]->release(); // the ends are remembered: the same pad again picks this cable up where it is
        return;
    }
    if (target_ != target || area_ != source.area) {
        cables_[live_]->release();
        live_ = 1 - live_;
    }
    target_ = target;
    area_ = source.area;
    cables_[live_]->connect(source, *target, colour);
}

} // namespace synth::ui
