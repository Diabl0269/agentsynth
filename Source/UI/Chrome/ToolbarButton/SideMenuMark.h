#pragma once

#include "UI/Theme/Theme.h"
#include <functional>
#include <initializer_list>
#include <juce_events/juce_events.h>
#include <juce_graphics/juce_graphics.h>
#include <juce_gui_basics/juce_gui_basics.h>

namespace synth::ui {

// An icon button with a side menu (the Timeline's Clip sizing chip and the pen): a small notch in the lower-right
// corner marks the menu, and the menu opens by a corner press, a held press or a right-click (SideMenuGesture).

/** How far the notch's legs run along the chip's right and bottom edges, in px. */
constexpr float kSideMenuNotchLeg = 12.0f;
/** The Draw pen's leg: the pen is 24 px square, so the rounded corner leaves a 12 px notch only a few pixels showing;
 * 15 px is as far as the hypotenuse can reach before it meets the pen's shape icons. */
constexpr float kSideMenuPenNotchLeg = 15.0f;
/** The square in the chip's lower-right corner whose press opens the menu, in px. */
constexpr int kSideMenuCornerSize = 12;

/** The notch's leg on a chip with corner radius `chipRadius`: `minLeg` (kSideMenuNotchLeg, the pen's own longer one),
 * longer on a very round chip so the arc that rounds its corner never leaves only a sliver of the notch. */
float sideMenuNotchLegFor(float chipRadius, float minLeg = kSideMenuNotchLeg) noexcept;

/** The ink of the notch on a chip filled with any of `fills` (the first is the chip's own painted fill): that colour
 *  pushed about 50% toward black on a light chip, about 45% toward white on a dark one, and further in small steps
 *  (never to pure black or white) until it holds 3.5:1 against every fill and each fill darkened by Rich depth's shade.
 */
juce::Colour sideMenuNotchInk(std::initializer_list<juce::Colour> fills);

/** The notch ink on a chip that is lit `litAmount` of the way (0 at rest, 1 fully lit): the resting ink above, eased
 *  toward the chip's colour pushed 80% or more toward `litGlyphInk` (the lit glyph's own colour) until it holds 4.5:1
 *  against every fill and each fill darkened by Rich depth's shade, so a lit chip's notch stands apart from the chip
 *  and its border instead of reading as a tone of them. */
juce::Colour sideMenuNotchInk(std::initializer_list<juce::Colour> fills, juce::Colour litGlyphInk, float litAmount);

/** Paints the notch clipped to the chip's rounded border; `squash` is the chip's press squash about its centre. */
void paintSideMenuNotch(juce::Graphics& g, juce::Rectangle<float> chip, float chipRadius, juce::Point<float> squash,
                        juce::Colour ink, bool enabled, float minLeg = kSideMenuNotchLeg);

/** True for a point (button coordinates) in the chip's lower-right press corner: kSideMenuCornerSize square, at most
 *  half the chip's smaller side less 1 px, so the centre of a small chip is never in it. */
bool isInSideMenuCorner(juce::Point<int> point, juce::Rectangle<int> chipBounds) noexcept;

// The gesture half of the side menu: a right-click or a left press in the corner opens the menu at once and picks
// nothing; a left press held for kHoldMs opens it and swallows the release; a drag past 4 px or leaving the button
// cancels the hold. A button owns one and forwards mouseDown / mouseDrag / mouseUp / mouseExit; mouseDown returns true
// when the press was the gesture's (the button then skips its own press). Message thread only.
class SideMenuGesture : private juce::Timer {
public:
    static constexpr int kHoldMs = 400;

    SideMenuGesture() = default;
    ~SideMenuGesture() override { stopTimer(); }

    /** Where a corner press lands, in the button's coordinates. */
    std::function<juce::Rectangle<int>()> chipBounds;
    /** Opens the menu. */
    std::function<void()> onOpen;
    /** The button drops its pressed look: a hold swallowed the press, so no click will follow. */
    std::function<void()> onPressSwallowed;
    /** After a hold opened the menu, the release lands here (screen position) while the hold is still down. */
    std::function<void(juce::Point<int>)> onHoldReleased;

    /** True when the press opened the menu (right-click, corner) or armed the hold; the button then skips its own
     *  mouseDown for an opening press and calls it normally for an armed one. */
    bool mouseDown(const juce::MouseEvent& e);
    /** True when the drag belongs to the gesture (a menu press), so the button ignores it. */
    bool mouseDrag(const juce::MouseEvent& e);
    /** True when the release belongs to the gesture (it opened the menu), so the button must not click. */
    bool mouseUp(const juce::MouseEvent& e);
    void mouseExit();

    /** True from the moment a hold opened the menu until that press is released. */
    bool isHoldGestureDown() const noexcept { return holdFired_; }
    /** Test seam: what the hold timer does when it fires (headless tests have no message loop). */
    void holdElapsedForTest() { timerCallback(); }
    bool isHoldPendingForTest() const noexcept { return isTimerRunning(); }

private:
    void timerCallback() override;
    void open();

    bool menuPress_ = false;
    bool holdFired_ = false;
};

} // namespace synth::ui
