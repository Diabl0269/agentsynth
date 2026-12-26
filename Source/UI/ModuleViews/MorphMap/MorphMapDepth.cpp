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
    modFadeDriver_.stepForTest(ms);
}

int MorphMap::depthTarget() const noexcept {
    return !cursorSelected_ && selected_ >= 0 && selected_ < (int)dots_.size() ? selected_ : -1;
}

float MorphMap::drawnDotDepth(int index) const { return depthTween_.drawnAt(index, {dots_[(size_t)index].z, 0.0f}).x; }

float MorphMap::getShownDepth() const {
    const int target = depthTarget();
    return target >= 0 ? drawnDotDepth(target) : depthTween_.drawnAt(kCursorKey, {ringDepth_, 0.0f}).x;
}

float MorphMap::getDotDepthScale(int index) const {
    if (index < 0 || index >= (int)dots_.size() || reveal_ <= 0.0f)
        return 1.0f;
    const float ring = depthTween_.drawnAt(kCursorKey, {ringDepth_, 0.0f}).x;
    return 1.0f - kShrinkPerDepth * std::abs(drawnDotDepth(index) - ring) * reveal_;
}

float MorphMap::getDotDepthAlpha(int index) const {
    if (index < 0 || index >= (int)dots_.size() || reveal_ <= 0.0f)
        return 1.0f;
    const float ring = depthTween_.drawnAt(kCursorKey, {ringDepth_, 0.0f}).x;
    return 1.0f - kDimPerDepth * std::abs(drawnDotDepth(index) - ring) * reveal_;
}

juce::Colour MorphMap::getDepthSliderColour() const {
    const int target = depthTarget();
    return target >= 0 ? getDrawnDotColour(target) : synth::theme::themeOf(*this).colors.accent;
}

void MorphMap::setDepth(float z, bool glide) {
    z = juce::jlimit(0.0f, 1.0f, z);
    const float before = depthTween_.drawnAt(kCursorKey, {ringDepth_, 0.0f}).x;
    if (z == ringDepth_ && !glide)
        return;
    ringDepth_ = z;
    depthTween_.forceAnimateForTest(animatesOffScreenForTest());
    if (glide)
        depthTween_.retarget(kCursorKey, {before, 0.0f}, {z, 0.0f}, true);
    else
        depthTween_.erase(kCursorKey);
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

/** Sets the target's depth: the selected dot's, or the ring's. */
void MorphMap::moveDepth(float z) {
    const int target = depthTarget();
    const float current = target >= 0 ? dots_[(size_t)target].z : ringDepth_;
    if (z == current)
        return;
    depthTween_.erase(target >= 0 ? target : kCursorKey);
    if (target >= 0)
        dots_[(size_t)target].z = z;
    else
        ringDepth_ = z;
    refreshStopNames();
    refreshReadoutText();
    repaint();
    if (target >= 0) {
        if (onDotDepthMoved)
            onDotDepthMoved(target, z);
    } else if (onDepthMoved) {
        onDepthMoved(z);
    }
}

/** One key step of depth on the stop with `stopIndex` is one gesture bracket, like an arrow step. */
bool MorphMap::stepDepth(float dz, int stopIndex) {
    if (!depthOn_)
        return false;
    if (stopIndex >= 0)
        select(stopIndex);
    else if (stopIndex == -1)
        setCursorSelected(true);
    const int target = depthTarget();
    const float from = target >= 0 ? dots_[(size_t)target].z : ringDepth_;
    const float to = juce::jlimit(0.0f, 1.0f, from + dz);
    if (to == from)
        return true;
    endWheelGesture();
    const Gesture kind = depthGesture();
    if (onGestureStart)
        onGestureStart(kind);
    moveDepth(to);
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
        if (onGestureStart)
            onGestureStart(dragGesture_);
    }
    const int target = depthTarget();
    moveDepth(juce::jlimit(0.0f, 1.0f, (target >= 0 ? dots_[(size_t)target].z : ringDepth_) + dz));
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
