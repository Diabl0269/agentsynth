#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

// The visible tip of the mark the keyboard is on, for a row of marks that is one Tab stop (a song card's section blocks
// and track dots): the mark's own tooltip, beside the row, drawn and faded by the window's AppTooltipWindow, which
// also applies "Show info tooltips" (docs/layout/animation.md#tooltips). The row calls show() when focus arrives by
// keyboard and as Left and Right move, and hide() on focus loss, Esc and a mouse press.
class KeyboardTip final : private juce::ComponentMovementWatcher {
public:
    explicit KeyboardTip(juce::Component& row);
    ~KeyboardTip() override;

    /** Shows `mark`'s tooltip beside the row (nothing when the window has no AppTooltipWindow or hides info tips). */
    void show(juce::Component& mark);
    /** Takes the tip away; false when none was showing, so Esc can pass on. */
    bool hide();
    /** True from a show() that put a tip up until hide(). */
    bool isShowing() const noexcept { return mark_ != nullptr; }

private:
    using juce::ComponentMovementWatcher::componentMovedOrResized;
    using juce::ComponentMovementWatcher::componentVisibilityChanged;
    void componentMovedOrResized(bool wasMoved, bool wasResized) override;
    void componentPeerChanged() override;
    void componentVisibilityChanged() override;

    juce::Component& row_;
    juce::Component::SafePointer<juce::Component> mark_; // set while a tip is up
    // The window the tip went up in: the row may have left it by the time the tip has to go.
    juce::Component::SafePointer<juce::Component> window_;
};

} // namespace synth::ui
