#include "PointZoomView.h"

#include "ShortcutManager/ShortcutManager.h"
#include "UI/Layout/EdgeScrollPump.h"
#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/ScrollPolicy.h"
#include <array>
#include <cmath>
#include <utility>

namespace synth::ui {

namespace {
// exp(0.4 * 0.25) is about 10 percent for one notch of a mouse wheel.
constexpr double kWheelSensitivity = 0.4;
// A swipe of one wheel unit moves the view by this share of itself.
constexpr double kPanPerWheelUnit = 0.5;
constexpr double kEdgePx = 24.0;
constexpr double kEdgeSpansPerSecond = 1.2;

bool& scrollInverted() {
    static bool inverted = false;
    return inverted;
}

struct ZoomKey {
    PointZoomKey action;
    const char* id;
    juce::KeyPress fallback;
};

const std::array<ZoomKey, 3>& zoomKeys() {
    using Mods = juce::ModifierKeys;
    static const std::array<ZoomKey, 3> keys{
        ZoomKey{PointZoomKey::in, "zoomInHorizontal", juce::KeyPress('=', Mods::commandModifier, 0)},
        ZoomKey{PointZoomKey::out, "zoomOutHorizontal", juce::KeyPress('-', Mods::commandModifier, 0)},
        ZoomKey{PointZoomKey::fit, "pointEditorZoomFit",
                juce::KeyPress('0', Mods::commandModifier | Mods::shiftModifier, 0)}};
    return keys;
}
} // namespace

void setPointZoomScrollInverted(bool inverted) { scrollInverted() = inverted; }
bool isPointZoomScrollInverted() { return scrollInverted(); }

std::optional<PointZoomKey> pointZoomKeyFor(const ShortcutManager* shortcuts, const juce::KeyPress& key) {
    for (const auto& zoomKey : zoomKeys()) {
        const auto binding = shortcuts != nullptr ? shortcuts->getBinding(zoomKey.id) : zoomKey.fallback;
        if (binding.isValid() && ShortcutManager::keyPressMatches(binding, key))
            return zoomKey.action;
    }
    return std::nullopt;
}

namespace {
juce::String withKey(const juce::String& text, const char* joint, const ZoomKey& key, const ShortcutManager* shortcuts,
                     const char* does) {
    const auto name = shortcutHintFor(shortcuts, key.id, key.fallback);
    return name.isEmpty() ? text : text + joint + name + does;
}
} // namespace

juce::String withPointZoomKey(const juce::String& text, const ShortcutManager* shortcuts) {
    return withKey(text, "; ", zoomKeys()[0], shortcuts, " zooms");
}

juce::String pointZoomBarTooltip(const ShortcutManager* shortcuts) {
    return withKey(withKey("The part on screen", "; ", zoomKeys()[1], shortcuts, " zooms out"), "; ", zoomKeys()[2],
                   shortcuts, " shows all");
}

PointZoomView::PointZoomView(juce::Component& owner, std::function<Axis()> axis,
                             std::function<void(const PointViewZoom&)> changed)
    : owner_(owner)
    , axis_(std::move(axis))
    , changed_(std::move(changed))
    , vblank_(&owner)
    , pump_(std::make_unique<EdgeScrollPump>(owner)) {
    pump_->onFrame = [this] { scrollFrame(); };
}

PointZoomView::~PointZoomView() { driver_.stop(vblank_); }

void PointZoomView::setEnabled(bool enabled) {
    enabled_ = enabled;
    if (!enabled)
        setView({});
}

void PointZoomView::apply(const PointViewZoom& view) {
    if (view == view_)
        return;
    const auto before = std::exchange(view_, view);
    changed_(before);
    if (onViewChanged)
        onViewChanged();
}

void PointZoomView::setView(PointViewZoom view) {
    driver_.stop(vblank_);
    target_ = view.clamped();
    apply(target_);
}

void PointZoomView::glideTo(const PointViewZoom& view) {
    driver_.stop(vblank_);
    target_ = view;
    if (view == view_)
        return;
    const double ms = motionMs(kGlideMs, 0.0);
    if (ms <= 0.0 || !(forceAnimate_ || owner_.isShowing())) {
        apply(view);
        return;
    }
    driver_.start(
        vblank_, ms, easeOutCubic, [this, from = view_](float t) { apply(from.towards(target_, (double)t)); },
        [this] { apply(target_); });
}

bool PointZoomView::wheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& details) {
    if (!enabled_)
        return false;
    const auto axis = axis_();
    if (e.mods.isCommandDown() || e.mods.isCtrlDown()) {
        const double size = std::abs((double)dominantWheelDelta(details)) * kWheelSensitivity;
        const bool in = wheelGestureIsUpward(details) != scrollInverted();
        setView(view_.zoomedAround(view_.placeFor(e.position.x, axis.left, axis.width), std::exp(in ? size : -size)));
        return true;
    }
    if (!e.mods.isShiftDown() && std::abs(details.deltaX) <= std::abs(details.deltaY))
        return false;
    const float delta = details.deltaX != 0.0f ? details.deltaX : details.deltaY;
    setView(view_.pannedBy((double)scrollAmount(delta, false) * kPanPerWheelUnit * view_.span));
    return true;
}

bool PointZoomView::magnify(const juce::MouseEvent& e, float factor) {
    if (!enabled_)
        return false;
    const auto axis = axis_();
    setView(view_.zoomedAround(view_.placeFor(e.position.x, axis.left, axis.width), (double)factor));
    return true;
}

void PointZoomView::zoomBy(double factor, double anchor) {
    if (enabled_)
        glideTo(target_.zoomedAround(anchor, factor));
}

void PointZoomView::fit(bool glide) {
    if (glide)
        glideTo({});
    else
        setView({});
}

void PointZoomView::reveal(double place, bool glide) {
    if (!enabled_ || target_.isFit())
        return;
    const auto next = target_.showing(place, kRevealMargin);
    if (next == target_)
        return;
    if (glide || isGliding()) // a running glide bends toward the new place instead of jumping to it
        glideTo(next);
    else
        setView(next);
}

// -1..1: how hard the pointer pushes at an edge, full once it is past it.
double PointZoomView::edgePush() const {
    const auto axis = axis_();
    const double edge = std::min(kEdgePx, axis.width * 0.25);
    if (edge <= 0.0)
        return 0.0;
    const double left = std::min(axis.left + edge, pressX_);
    const double right = std::max(axis.left + axis.width - edge, pressX_);
    if (dragX_ < left)
        return view_.start > 0.0 ? -std::min(1.0, (left - dragX_) / edge) : 0.0;
    if (dragX_ > right)
        return view_.end() < 1.0 ? std::min(1.0, (dragX_ - right) / edge) : 0.0;
    return 0.0;
}

void PointZoomView::dragAt(double x, double pressX, std::function<void()> again) {
    if (!enabled_ || view_.isFit())
        return;
    dragX_ = x;
    pressX_ = pressX;
    dragAgain_ = std::move(again);
    if (edgePush() != 0.0)
        pump_->start();
}

void PointZoomView::endDrag() {
    dragAgain_ = nullptr;
    pump_->stop();
}

void PointZoomView::scrollFrame() {
    const double move = pump_->step(0, edgePush(), kEdgeSpansPerSecond * view_.span, 0.0);
    if (pump_->settled()) {
        pump_->stop();
        return;
    }
    const auto next = view_.pannedBy(move);
    if (next == view_)
        return;
    setView(next);
    if (const auto again = dragAgain_)
        again();
}

} // namespace synth::ui
