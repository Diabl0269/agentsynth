// ControllerSurfaceFollow.cpp (docs/control/midi-remote-ui.md#detect-mode): while Detect runs, the view slides to
// the newest or touched control, and stops once the user pans or zooms by hand. The glide moves panOffset_ only;
// under Reduce Motion, Animations Off or off screen it lands at once.

#include "ControllerSurfaceComponent.h"

#include "UI/Layout/ReducedMotion.h"

namespace synth::ui {

namespace {
constexpr double kFollowMs = 200.0;
} // namespace

void ControllerSurfaceComponent::setViewFollow(bool follow) {
    following_ = follow;
    if (!follow)
        followGlide_.stop();
}

void ControllerSurfaceComponent::noteUserMovedView() {
    following_ = false;
    followGlide_.stop();
}

void ControllerSurfaceComponent::revealControl(const juce::String& controlId) {
    if (following_)
        bringIntoView(controlId);
}

void ControllerSurfaceComponent::bringIntoView(const juce::String& controlId) {
    const auto* cell = findCellForTest(controlId);
    if (cell == nullptr || getLocalBounds().isEmpty())
        return;

    // The cell's resting place (its entrance and glide ignored), with the grid margin around it.
    const auto onScreen = cell->getBounds()
                              .toFloat()
                              .expanded((float)kCellMargin)
                              .transformedBy(juce::AffineTransform::scale(zoomLevel_).translated(panOffset_));
    const auto view = getLocalBounds().toFloat();
    // Per axis: the smallest move that brings it in; a cell bigger than the view shows its leading edge.
    const auto shift = [](float lo, float hi, float viewHi) {
        if (lo < 0.0f)
            return -lo;
        if (hi > viewHi)
            return std::max(viewHi - hi, -lo);
        return 0.0f;
    };
    const juce::Point<float> delta(shift(onScreen.getX(), onScreen.getRight(), view.getWidth()),
                                   shift(onScreen.getY(), onScreen.getBottom(), view.getHeight()));
    if (delta.isOrigin()) {
        followGlide_.stop();
        return;
    }

    const auto from = panOffset_;
    const auto to = from + delta;
    const auto land = [this, to] {
        panOffset_ = to;
        updateTransform();
    };
    if (!isShowing() || animationsOff() || prefersReducedMotion()) {
        followGlide_.stop();
        land();
        return;
    }
    followGlide_.start(
        followVblank_, kFollowMs, easeOutCubic,
        [this, from, delta](float t) {
            panOffset_ = from + delta * t;
            updateTransform();
        },
        land);
}

} // namespace synth::ui
