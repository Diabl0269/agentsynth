#pragma once

// PointZoomBar.h -- the thin scroll bar under a point editor that can zoom (PointZoomView.h): which part of the axis is
// on screen, and a drag pans. It fades in when the view zooms in and out again at fit; its place in the window is
// always kept, so nothing moves.
#include "UI/Layout/FadeVisibility.h"
#include <juce_gui_basics/juce_gui_basics.h>

class ShortcutManager;

namespace synth::ui {

class PointZoomView;

class PointZoomBar
    : public juce::Component
    , private juce::ScrollBar::Listener {
public:
    static constexpr int kHeight = 6;

    PointZoomBar();
    ~PointZoomBar() override;

    /** Follows `view`, which must outlive this. */
    void attachTo(PointZoomView& view);
    /** Lays the bar under `plot` (both in the parent's coordinates), in the gap below it. */
    void placeUnder(juce::Rectangle<int> plot);

    /** Names the bound zoom-out and show-all keys in the bar's tip; call again after a rebind. */
    void refreshTooltip(const ShortcutManager* shortcuts);

    bool isShown() const { return fade_.isShown(); }
    juce::ScrollBar& getBar() noexcept { return bar_; }

    void resized() override { bar_.setBounds(getLocalBounds()); }

private:
    struct Bar
        : juce::ScrollBar
        , juce::SettableTooltipClient {
        Bar()
            : juce::ScrollBar(false) {}
    };
    void scrollBarMoved(juce::ScrollBar*, double newRangeStart) override;
    void sync();

    PointZoomView* view_ = nullptr;
    Bar bar_;
    FadeVisibility fade_{&bar_};

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(PointZoomBar)
};

} // namespace synth::ui
