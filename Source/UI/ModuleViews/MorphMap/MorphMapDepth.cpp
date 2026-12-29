// MorphMapDepth.cpp -- the map's third direction: turning it on and off, the ring's and a dot's depth, the Morph Z
// slider on the right edge, and the wheel. The flat map's geometry and paint never depend on anything here while
// `reveal_` is 0.
#include "MorphMap.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Theme/AppLookAndFeel/AppLookAndFeel.h"
#include <cmath>

namespace synth::ui {

namespace {
constexpr float kShrinkPerDepth = 0.35f; // a dot a whole depth away from the ring is this much smaller
constexpr float kDimPerDepth = 0.5f;     // ... and this much fainter
constexpr double kModFadeMs = 120.0;
constexpr float kWheelScale = 0.25f;  // depth per unit of wheel delta (a mouse notch is about 0.1 to 0.25)
constexpr int kWheelIdleMs = 400;     // a wheel burst is one undo step: it ends this long after the last tick
constexpr float kMaxWheelStep = 0.1f; // one event never jumps further than a big arrow step
} // namespace

void MorphMap::set3D(bool on, bool animate) {
    if (on == depthOn_)
        return;
    endWheelGesture();
    depthOn_ = on;
    const float from = reveal_;
    const float to = on ? 1.0f : 0.0f;
    revealAlpha_ = 1.0f;
    updateDepthStop();
    refreshStopNames();
    const bool can = animate && !animationsOff() && (isShowing() || animatesOffScreenForTest());
    if (!can) {
        revealDriver_.stop(depthUpdater_);
        reveal_ = to;
        layoutStops();
        repaint();
        return;
    }
    if (prefersReducedMotion()) { // lands at once; the slider fades in (or, off, is simply gone)
        reveal_ = to;
        revealAlpha_ = on ? 0.0f : 1.0f;
        revealDriver_.start(
            depthUpdater_, motionMs(kDepthMotionMs, kDepthMotionMs * 0.5), [](float t) { return t; },
            [this](float t) {
                revealAlpha_ = depthOn_ ? t : 1.0f;
                repaint();
            });
    } else {
        revealDriver_.start(
            depthUpdater_, kDepthMotionMs, [](float t) { return easeOutCubic(t); },
            [this, from, to](float t) {
                reveal_ = from + (to - from) * t;
                layoutStops();
                repaint();
            },
            [this, to] {
                reveal_ = to;
                layoutStops();
                repaint();
            });
    }
    layoutStops();
    repaint();
}

void MorphMap::stepDepthMotionForTest(double ms) {
    revealDriver_.stepForTest(ms);
    extraDriver_.stepForTest(ms);
    modFadeDriver_.stepForTest(ms);
}

int MorphMap::depthTarget() const noexcept {
    return !cursorSelected_ && selected_ >= 0 && selected_ < (int)dots_.size() ? selected_ : -1;
}

/** How far dot `index` is from the ring across depth and every direction that counts, 0..1. */
float MorphMap::hiddenDistance(int index) const {
    float sum = 0.0f;
    for (int axis = 0; axis < kHiddenAxes; ++axis)
        if (axis == 0 || isAxisActive(axis)) {
            const float d = drawnHidden(index, axis) - drawnHidden(-1, axis);
            sum += d * d;
        }
    return juce::jmin(1.0f, std::sqrt(sum));
}

float MorphMap::getDotDepthScale(int index) const {
    if (index < 0 || index >= (int)dots_.size() || reveal_ <= 0.0f)
        return 1.0f;
    return 1.0f - kShrinkPerDepth * hiddenDistance(index) * reveal_;
}

float MorphMap::getDotDepthAlpha(int index) const {
    if (index < 0 || index >= (int)dots_.size() || reveal_ <= 0.0f)
        return 1.0f;
    return 1.0f - kDimPerDepth * hiddenDistance(index) * reveal_;
}

juce::Colour MorphMap::getDepthSliderColour() const {
    const int target = depthTarget();
    return target >= 0 ? getDrawnDotColour(target) : synth::theme::themeOf(*this).colors.accent;
}

void MorphMap::setDepth(float z, bool glide, int axis) {
    z = juce::jlimit(0.0f, 1.0f, z);
    const float before = drawnHidden(-1, axis);
    if (z == hiddenValue(-1, axis) && !glide)
        return;
    storeHidden(-1, axis, z);
    depthTween_.forceAnimateForTest(animatesOffScreenForTest());
    if (glide)
        depthTween_.retarget(hiddenKey(-1, axis), {before, 0.0f}, {z, 0.0f}, true);
    else
        depthTween_.erase(hiddenKey(-1, axis));
    refreshStopNames();
    repaint();
}

void MorphMap::startModFade() {
    const float to = depthTarget() < 0 ? 1.0f : 0.0f;
    if (to == depthModAlpha_)
        return;
    const float from = depthModAlpha_;
    if (animationsOff() || reveal_ <= 0.0f || (!isShowing() && !animatesOffScreenForTest())) {
        modFadeDriver_.stop(depthUpdater_);
        depthModAlpha_ = to;
        repaint();
        return;
    }
    modFadeDriver_.start(
        depthUpdater_, kModFadeMs, [](float t) { return t; },
        [this, from, to](float t) {
            depthModAlpha_ = from + (to - from) * t;
            repaint();
        },
        [this, to] { depthModAlpha_ = to; });
}

/** Sets the target's place on hidden axis `axis`: the selected dot's, or the ring's. */
void MorphMap::moveDepth(float z, int axis) {
    const int target = depthTarget();
    if (z == hiddenValue(target, axis))
        return;
    depthTween_.erase(hiddenKey(target, axis));
    storeHidden(target, axis, z);
    refreshStopNames();
    refreshReadoutText();
    repaint();
    if (target >= 0) {
        if (axis == 0 && onDotDepthMoved)
            onDotDepthMoved(target, z);
        else if (axis > 0 && onDotExtraMoved)
            onDotExtraMoved(target, axis, z);
    } else if (axis == 0 && onDepthMoved) {
        onDepthMoved(z);
    } else if (axis > 0 && onExtraMoved) {
        onExtraMoved(axis, z);
    }
}

/** One key step on the stop with `stopIndex` is one gesture bracket, like an arrow step: a bar's stop steps its own
    direction, Page Up / Down on a dot or the ring steps depth. A greyed bar takes the key and does nothing. */
bool MorphMap::stepDepth(float dz, int stopIndex) {
    if (!depthOn_)
        return false;
    const int axis = juce::jmax(0, -4 - stopIndex);
    if (!isAxisActive(axis))
        return true;
    if (stopIndex >= 0)
        select(stopIndex);
    else if (stopIndex == -1)
        setCursorSelected(true);
    const float from = hiddenValue(depthTarget(), axis);
    const float to = juce::jlimit(0.0f, 1.0f, from + dz);
    if (to == from)
        return true;
    endWheelGesture();
    const Gesture kind = depthGesture();
    gestureAxis_ = axis;
    if (onGestureStart)
        onGestureStart(kind);
    moveDepth(to, axis);
    readoutAxis_ = axis;
    showReadout(ReadoutFor::StripZ);
    holdReadoutBriefly();
    if (onGestureEnd)
        onGestureEnd(kind);
    return true;
}

/** Depth by the wheel: always in a window (`setWheelChangesDepth`), on a card only while a dot or the ring is held, so
    the wheel otherwise still reaches the canvas and pans it. */
void MorphMap::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    const bool holding = drag_ == Drag::Dot || drag_ == Drag::Cursor;
    if (!depthOn_ || !(holding || wheelAlways_)) {
        juce::Component::mouseWheelMove(e, wheel);
        return;
    }
    const float dz =
        juce::jlimit(-kMaxWheelStep, kMaxWheelStep, (wheel.isReversed ? -wheel.deltaY : wheel.deltaY) * kWheelScale);
    if (dz == 0.0f)
        return;
    if (holding) {
        if (!gestureOpen_) {
            gestureOpen_ = true;
            dragMoved_ = true;
            dragGesture_ = drag_ == Drag::Dot ? Gesture::Dot : Gesture::Cursor;
            if (onGestureStart)
                onGestureStart(dragGesture_);
        }
    } else if (!wheelGestureOpen_) {
        wheelGestureOpen_ = true;
        dragGesture_ = depthGesture();
        gestureAxis_ = 0;
        if (onGestureStart)
            onGestureStart(dragGesture_);
    }
    const int target = depthTarget();
    moveDepth(juce::jlimit(0.0f, 1.0f, hiddenValue(target, 0) + dz));
    readoutAxis_ = 0;
    showReadout(ReadoutFor::StripZ);
    if (holding)
        return;
    holdReadoutBriefly();
    const int token = ++wheelToken_;
    juce::Timer::callAfterDelay(kWheelIdleMs, [safe = juce::Component::SafePointer<MorphMap>(this), token] {
        if (safe != nullptr && safe->wheelToken_ == token)
            safe->endWheelGesture();
    });
}

void MorphMap::endWheelGesture() {
    if (!wheelGestureOpen_)
        return;
    wheelGestureOpen_ = false;
    ++wheelToken_;
    if (onGestureEnd)
        onGestureEnd(dragGesture_);
}

} // namespace synth::ui
