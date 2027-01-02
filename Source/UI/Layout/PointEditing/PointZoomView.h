#pragma once

// PointZoomView.h -- what moves a point editor's PointViewZoom: Cmd+wheel and a pinch zoom at the pointer and a
// sideways swipe (Shift+wheel) pans, all following the hand; a key zoom, a fit, and a pan that brings a dot into view
// ease (160 ms, at once with less motion or Animations Off); a dot dragged to the edge scrolls. Shared by the curve
// editor and the EQ curve. Off until a window switches it on, and while it is off every event is left to the component
// behind, so a card on the canvas keeps zooming the canvas. docs/control/point-editing.md, "Zoom".
#include "PointViewZoom.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>
#include <optional>

class ShortcutManager;

namespace synth::ui {

class EdgeScrollPump;

/** The wheel direction of "Scroll up to zoom in" (Preferences), for every point editor; the default is up. */
void setPointZoomScrollInverted(bool inverted);
bool isPointZoomScrollInverted();

/** The three keys: the app's zoomInHorizontal / zoomOutHorizontal and pointEditorZoomFit. */
enum class PointZoomKey { in, out, fit };
/** Which one `key` is in `shortcuts`; with no table the defaults stand. */
std::optional<PointZoomKey> pointZoomKeyFor(const ShortcutManager* shortcuts, const juce::KeyPress& key);
/** An editor's tip with the key that zooms in: "...; Cmd+= zooms". A tip is capped at 90 characters, so the other two
 * keys are on the scroll bar, which shows up once the view is zoomed. */
juce::String withPointZoomKey(const juce::String& text, const ShortcutManager* shortcuts);
/** The scroll bar's tip: what it shows, and the keys that zoom out and show all. */
juce::String pointZoomBarTooltip(const ShortcutManager* shortcuts);

class PointZoomView {
public:
    /** One press of a zoom key, as everywhere else in the app. */
    static constexpr double kKeyFactor = 1.25;
    static constexpr double kGlideMs = 160.0;
    /** How far inside the view's edges a dot is brought, as a share of the view. */
    static constexpr double kRevealMargin = 0.08;

    /** The axis' pixels at fit in the owner's coordinates. */
    struct Axis {
        double left = 0.0;
        double width = 0.0;
    };

    /** `changed` runs after every change, with the view as it was; the owner moves what it holds in pixels and
     *  repaints. */
    PointZoomView(juce::Component& owner, std::function<Axis()> axis,
                  std::function<void(const PointViewZoom& before)> changed);
    ~PointZoomView();

    void setEnabled(bool enabled);
    bool isEnabled() const noexcept { return enabled_; }
    const PointViewZoom& view() const noexcept { return view_; }
    /** Where a running glide ends, else the view. */
    const PointViewZoom& target() const noexcept { return target_; }

    /** True when the wheel was a zoom or a pan and is used up. */
    bool wheel(const juce::MouseEvent& e, const juce::MouseWheelDetails& details);
    bool magnify(const juce::MouseEvent& e, float factor);

    /** Zooms round the place `anchor`, eased; presses add up. */
    void zoomBy(double factor, double anchor);
    /** `glide` false lands at once (another curve took the place). */
    void fit(bool glide = true);
    /** Brings `place` into view when it is outside; `glide` false follows something that itself moves smoothly. */
    void reveal(double place, bool glide = true);
    /** The view at once, stopping a glide (the scroll bar). */
    void setView(PointViewZoom view);

    /** During a drag pressed at `pressX`: the pointer is at x. Near or past the edge of a zoomed plot the view scrolls,
     *  and `again` runs after each step, so the drag follows what came under the pointer. A press that was itself near
     *  the edge scrolls only once the pointer goes on toward it. */
    void dragAt(double x, double pressX, std::function<void()> again);
    void endDrag();

    /** Runs beside `changed`, for the scroll bar. */
    std::function<void()> onViewChanged;

    // ---- Tests ----
    void forceAnimateForTest(bool force) noexcept { forceAnimate_ = force; }
    void stepForTest(double ms) { driver_.stepForTest(ms); }
    bool isGliding() const noexcept { return driver_.isRunning(); }
    EdgeScrollPump& edgeScrollForTest() { return *pump_; }

private:
    void apply(const PointViewZoom& view);
    void glideTo(const PointViewZoom& view);
    void scrollFrame();
    double edgePush() const;

    juce::Component& owner_;
    std::function<Axis()> axis_;
    std::function<void(const PointViewZoom&)> changed_;
    bool enabled_ = false;
    bool forceAnimate_ = false;
    PointViewZoom view_;
    PointViewZoom target_;
    juce::VBlankAnimatorUpdater vblank_;
    AnimationDriver driver_;
    std::unique_ptr<EdgeScrollPump> pump_;
    std::function<void()> dragAgain_;
    double dragX_ = 0.0;
    double pressX_ = 0.0;
};

} // namespace synth::ui
