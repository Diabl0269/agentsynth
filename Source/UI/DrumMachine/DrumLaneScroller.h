#pragma once

#include "TestMode/TestModeStateSource.h"
#include "UI/Layout/FadeVisibility.h"
#include "UI/Layout/ScrollTween.h"
#include "UI/Layout/UIAnimation.h"
#include <functional>
#include <juce_gui_basics/juce_gui_basics.h>
#include <vector>

namespace synth::ui {

/**
 * The lanes' scroll bar. A juce::ScrollBar paints and drags nothing when it is shorter than about 44 px, and one lane
 * is 36, so this one works out its own thumb; the look is still the theme's.
 */
class DrumLaneScrollBar : public juce::ScrollBar {
public:
    static constexpr int kMinThumb = 20; ///< the theme's shortest thumb

    DrumLaneScrollBar()
        : juce::ScrollBar(true) {}

    void paint(juce::Graphics& g) override;
    void mouseDown(const juce::MouseEvent& e) override;
    void mouseDrag(const juce::MouseEvent& e) override;
    void mouseUp(const juce::MouseEvent&) override;

private:
    juce::Range<int> thumb() const;

    double dragStart_ = 0.0;
    bool dragging_ = false;
};

/**
 * The clipped window the drum machine's lanes stack in. The owner sizes it to what the panel has room for and hands it
 * each lane's height (a folded lane is 0); the lanes it cannot show are scrolled to, by the wheel over the lanes, the
 * scroll bar at the right edge of the gutter (shown only while there is more to see), opening a lane, or giving one the
 * keyboard. docs/timeline/drum-machine.md#lanes-under-the-grid.
 */
class DrumLaneScroller
    : public juce::Component
    , public synth::testmode::StateSource
    , private juce::ScrollBar::Listener {
public:
    static constexpr double kRevealMs = 160.0;
    static constexpr double kReducedRevealMs = 80.0;
    static constexpr double kPixelsPerWheelUnit = 80.0; ///< the drum rows' own wheel speed

    /** The most the lanes may take of `room` (the height rows and lanes share): what `minGrid` leaves, but never less
     *  than one `minLane` while that still leaves one `row` of grid. */
    static int viewportCap(int room, int minGrid, int minLane, int row) noexcept;

    DrumLaneScroller();
    ~DrumLaneScroller() override;

    /** Adds a lane under the ones already added; `name` is what getState reports it as. */
    void addLane(juce::Component& lane, const juce::String& name);
    /** Where the scroll bar ends: the right edge of the lanes' name gutter. */
    void setGutterWidth(int width) noexcept { gutterWidth_ = width; }
    /** The panel's "invert scroll" preference. */
    std::function<bool()> isScrollInverted;

    /** Lays the lanes out at these heights (one per added lane, in order) behind the current scroll position. */
    void setLaneHeights(const std::vector<int>& heights);
    /** What getState reports beside the scroll position. */
    void setGridHeightForState(int height) noexcept { gridHeight_ = height; }

    int getScrollOffset() const noexcept { return static_cast<int>(std::lround(scroll_)); }
    int getMaxScrollOffset() const noexcept;
    void setScrollOffset(double offset);

    /** A lane is about to grow: followOpening(t) then eases the scroll so it ends up in view as it does. */
    void beginOpening(int lane);
    /** `t` is the lane motion's eased progress; 1 lands and forgets the lane. */
    void followOpening(float t);
    /** Scrolls just far enough to show the lane, eased like a lane opening. */
    void revealLane(int lane);

    juce::ScrollBar& getScrollBar() noexcept { return bar_; }
    bool isScrollingToLane() const noexcept { return revealAnim_.isRunning(); }
    /** Tests: land a running reveal, and animate though the window is off screen. */
    void finishMotionForTest() { revealAnim_.completeForTest(); }

    void resized() override { place(); }
    void mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) override;
    void focusOfChildComponentChanged(FocusChangeType cause) override;
    void addTestModeState(juce::DynamicObject& into) const override;

private:
    struct Entry {
        juce::Component* lane = nullptr;
        juce::String name;
        int height = 0;
    };

    void scrollBarMoved(juce::ScrollBar*, double newRangeStart) override;
    int contentHeight() const noexcept;
    double offsetShowing(int lane, double from) const noexcept;
    void place();
    void stopMotion();

    std::vector<Entry> lanes_;
    double scroll_ = 0.0;
    int gutterWidth_ = 0;
    int gridHeight_ = 0;
    int opening_ = -1;
    double openingFrom_ = 0.0;
    DrumLaneScrollBar bar_;
    FadeVisibility barFade_{&bar_};
    juce::VBlankAnimatorUpdater vblank_{this};
    AnimationDriver revealAnim_;
    WheelScrollRouter wheel_;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR(DrumLaneScroller)
};

} // namespace synth::ui
