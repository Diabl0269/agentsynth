#pragma once

// The window the mod dot's panel lives in: it draws the panel's one outline (body and arrow together), its shadow
// and its fill, and keeps the panel beside the dot, sliding it up or down as the panel grows so it stays on screen
// while the arrow stays level with the dot. The window itself is transparent and never changes size; everything it
// draws (the outline, the shadow and the panel) lives in one full-size child "body", which is what grows out of the
// dot and shrinks back into it (a native window cannot be scaled, a child can). Not modal: a click outside closes it
// (unless `keepOpenOnOutsideClick` says a canvas pick is under way), Esc closes it, the panel's own controls take
// the keyboard, and a key none of them uses goes to the app (`onAppShortcut`).
// docs/modules/modulation.md#the-mod-dot-menu.

#include "ModDotPanelGeometry.h"
#include "UI/Layout/AppTooltipWindow.h"
#include "UI/Layout/FadeAmount.h"
#include "UI/Layout/HoverTipBlock.h"
#include "UI/Layout/PopupMotion.h"
#include "UI/Theme/PopoverTheme.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <memory>

namespace synth::ui {

class ModDotCanvasPicker;
class PickThroughVeil;
class PressOutsideShape;

class ModDotPanelFrame final
    : public juce::Component
    , private juce::ComponentListener
    , private juce::Timer {
public:
    // The grow: the panel scales from 40% to 100% about the dot's centre with a 3% overshoot over 200 ms while it
    // fades in over the first 120 ms; it shrinks back into the dot (to 4%, about the dot's centre) while fading over
    // 140 ms, so it ends on the dot it grew out of. Reduce Motion is the shared plain 80 ms fade with no scale.
    static constexpr float kInStartScale = popup_motion::kGrowInStartScale;
    static constexpr float kOutEndScale = popup_motion::kGrowOutEndScale;
    static constexpr double kInMs = popup_motion::kGrowInMs;
    static constexpr double kOutMs = popup_motion::kGrowOutMs;
    static constexpr float kFadeInFraction = popup_motion::kGrowFadeInFraction; // 120 ms of the 200
    /** The window's transparent margin around the panel, which the shadow lives in. */
    static constexpr int kShadow = synth::theme::kPopoverShadowReach;
    /** On the arrow's side the margin ends at the dot, so the dot or jack still takes its own presses and drags. */
    static constexpr int kArrowSideMargin = modDotPanel::kArrowLength + modDotPanel::kGap;

    /** `content` is the panel; `anchor` the dot it points at, `dot` its bounds and `area` the room the panel may use
     *  (a display's usable area), both in the space the frame's bounds are in (the screen, for a window). */
    ModDotPanelFrame(std::unique_ptr<juce::Component> content, juce::Component& anchor, juce::Rectangle<int> dot,
                     juce::Rectangle<int> area);
    ~ModDotPanelFrame() override;

    /** Gives the window its own tooltip: the main window's covers only its own component tree, so without this
     *  none of the panel's controls would ever show one. `appProperties` carries the "Show info tooltips"
     *  preference (may be null). Call before showOnDesktop. */
    void installTooltipWindow(juce::ApplicationProperties* appProperties);
    synth::ui::AppTooltipWindow* tooltipWindow() noexcept { return tooltipWindow_.get(); }

    /** Puts the frame on the desktop, in front, with the soft entrance every popup has. */
    void showOnDesktop();
    /** Closes through the soft exit; `onClosed` runs when it is gone (at once when it has no native window). */
    void close();
    bool isClosing() const noexcept { return closing_; }
    /** The panel was asked to open again while it fades out: cuts the fade short (it is then gone). */
    void finishClosingNow();
    /** The motion the frame attaches to its window (a test attaches it to a peer-less frame). */
    popup_motion::Style motionStyle() const;
    /** The room left for the panel's own height. */
    int maxContentHeight() const;
    /** Where the panel body sits, in the frame's own coordinates. */
    const modDotPanel::Placement& placement() const noexcept { return local_; }
    /** The child that draws the panel and takes the grow's scale. */
    juce::Component& body() noexcept;

    /** The anchor is a region of a bigger component: only a press inside the anchor bounds the frame was made with is
     *  the owner's own click (it toggles the panel itself); a press elsewhere on that component closes the panel. */
    void setAnchorIsRegion(bool region) noexcept { anchorIsRegion_ = region; }

    /** A canvas pick began: the panel fades back, and moves, presses and the wheel anywhere on it but `button` go to
     *  `picker`, so what the panel covers can be picked too. */
    void beginPickThrough(ModDotCanvasPicker& picker, juce::Component& button);
    /** The pick ended: the panel comes back and takes its own presses. */
    void endPickThrough();
    bool isPickingThrough() const noexcept { return veil_ != nullptr; }

    std::function<void()> onClosed;
    /** Asked on a press outside the panel; true keeps the panel open. */
    std::function<bool()> keepOpenOnOutsideClick;
    /** Whether a press at this screen point, outside this panel, leaves it open. */
    std::function<bool(juce::Point<int>)> keepOpenOnPressAt;
    /** Asked before Esc closes this panel; true means something opened over it took the key instead. */
    std::function<bool()> escapeGoesElsewhere;
    /** Offered every key but Esc after the focused child and its parents declined it; true means the app took it
     *  (Space, Cmd+Z, Cmd+J...). Null: the panel keeps every key. */
    std::function<bool(const juce::KeyPress&)> onAppShortcut;

    bool hitTest(int x, int y) override;
    void resized() override;
    bool keyPressed(const juce::KeyPress& key) override;

private:
    class Body;
    void reposition();
    static juce::BorderSize<int> marginsFor(bool arrowOnLeft);
    void componentMovedOrResized(juce::Component& component, bool wasMoved, bool wasResized) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent& e) override;
    void timerCallback() override;

    std::unique_ptr<juce::Component> content_;
    std::unique_ptr<Body> body_;
    juce::Component::SafePointer<juce::Component> anchor_;
    juce::Rectangle<int> area_;
    juce::Rectangle<int> dot_; // the anchor's bounds when the panel opened
    modDotPanel::Placement local_;
    juce::Path outline_;
    std::unique_ptr<PickThroughVeil> veil_;        // up only while a canvas pick runs
    std::unique_ptr<PickThroughVeil> retiredVeil_; // parked: a press on it can end the pick
    FadeAmount fadedBack_{*this};
    HoverTipBlock pickTipBlock_; // held while a canvas pick runs: its label by the pointer is the one readout
    std::unique_ptr<AppTooltipWindow> tooltipWindow_;
    bool closing_ = false;
    bool listening_ = false;
    bool anchorIsRegion_ = false;
    PressOutsideShape& pressOutside();
    std::unique_ptr<PressOutsideShape> pressOutsideShape_; // made on the first margin press
};

} // namespace synth::ui
