#include "SideMenuMark.h"

#include <algorithm>
#include <cmath>

namespace synth::ui {

// Concern: the menu mark shared by the icon buttons that have a side menu, and the gesture that opens it.

namespace {
constexpr float kNotchDisabledAlpha = 0.4f;
constexpr float kNotchLeg = 5.0f;
constexpr float kNotchMinLeg = 3.0f;
constexpr float kNotchGap = 1.25f; // from the rounded corner's curve to the hypotenuse
constexpr int kHoldDragPx = 4;
} // namespace

// A solid right triangle in the corner, its right angle at V, pointing into the corner. V is placed so the hypotenuse's
// nearest point to the rounded corner sits kNotchGap inside the curve: d = ceil(r - (r - gap) / sqrt 2) from each edge.
juce::Path sideMenuNotchPath(juce::Rectangle<float> innerRect, float innerRadius, juce::Point<float> squash,
                             float reach) {
    const float gapRadius = std::max(0.0f, innerRadius - kNotchGap);
    const float d = std::ceil(innerRadius - gapRadius / std::sqrt(2.0f));
    const float vx = std::round(innerRect.getRight() - d);
    const float vy = std::round(innerRect.getBottom() - d);
    const float leg = std::clamp(reach - 2.0f * d, kNotchMinLeg, kNotchLeg);
    juce::Path notch;
    notch.addTriangle(vx - leg, vy, vx, vy, vx, vy - leg);
    notch.applyTransform(
        juce::AffineTransform::scale(squash.x, squash.y, innerRect.getCentreX(), innerRect.getCentreY()));
    return notch;
}

void paintSideMenuNotch(juce::Graphics& g, juce::Rectangle<float> innerRect, float innerRadius,
                        juce::Point<float> squash, juce::Colour ink, bool enabled, float reach) {
    g.setColour(enabled ? ink : ink.withMultipliedAlpha(kNotchDisabledAlpha));
    g.fillPath(sideMenuNotchPath(innerRect, innerRadius, squash, reach));
}

bool isInSideMenuCorner(juce::Point<int> point, juce::Rectangle<int> chipBounds) noexcept {
    // On a very small chip the corner stops short of the centre, so a press on the glyph is never a menu press.
    const int size = std::min(kSideMenuCornerSize, std::min(chipBounds.getWidth(), chipBounds.getHeight()) / 2 - 1);
    return juce::Rectangle<int>(chipBounds.getRight() - size, chipBounds.getBottom() - size, size, size)
        .contains(point);
}

void SideMenuGesture::open() {
    if (onOpen)
        onOpen();
}

// A right-click or a corner press opens at once and is not a click; any other left press arms the hold timer and is
// left to the button. A hold that fires opens the menu and eats the release, so it does not also click.
bool SideMenuGesture::mouseDown(const juce::MouseEvent& e) {
    menuPress_ = false;
    holdFired_ = false;
    if (e.mods.isPopupMenu() ||
        (e.mods.isLeftButtonDown() && chipBounds && isInSideMenuCorner(e.getPosition(), chipBounds()))) {
        menuPress_ = true;
        if (onPressSwallowed)
            onPressSwallowed();
        open();
        return true;
    }
    if (e.mods.isLeftButtonDown())
        startTimer(kHoldMs);
    return false;
}

bool SideMenuGesture::mouseDrag(const juce::MouseEvent& e) {
    if (menuPress_ || holdFired_)
        return true;
    if (e.getDistanceFromDragStart() > kHoldDragPx)
        stopTimer();
    return false;
}

bool SideMenuGesture::mouseUp(const juce::MouseEvent& e) {
    stopTimer();
    if (menuPress_) {
        menuPress_ = false;
        return true;
    }
    if (holdFired_) {
        if (onPressSwallowed)
            onPressSwallowed();
        // holdFired_ stays set across the callback: the menu ignores outside input while the press is down.
        if (onHoldReleased)
            onHoldReleased(e.getScreenPosition());
        holdFired_ = false;
        return true;
    }
    return false;
}

void SideMenuGesture::mouseExit() { stopTimer(); }

void SideMenuGesture::timerCallback() {
    stopTimer();
    holdFired_ = true;
    if (onPressSwallowed)
        onPressSwallowed();
    open();
}

} // namespace synth::ui
