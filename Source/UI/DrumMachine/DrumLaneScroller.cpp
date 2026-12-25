// DrumLaneScroller: the clipped, scrollable window of the drum machine's lanes.
// docs/timeline/drum-machine.md#lanes-under-the-grid.

#include "DrumLaneScroller.h"

#include "UI/Layout/ReducedMotion.h"
#include "UI/Timeline/ScrollPolicy.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

int DrumLaneScroller::viewportCap(int room, int minGrid, int minLane, int row) noexcept {
    return std::max(0, std::max(room - minGrid, std::min(minLane, room - row)));
}

juce::Range<int> DrumLaneScrollBar::thumb() const {
    const double total = getRangeLimit().getLength();
    const double shown = getCurrentRange().getLength();
    if (total <= shown)
        return {0, getHeight()};
    const int shortest = std::min(kMinThumb, getHeight() / 2);
    const int size = juce::jlimit(shortest, getHeight(), juce::roundToInt(getHeight() * shown / total));
    const int top = juce::roundToInt((getHeight() - size) * getCurrentRange().getStart() / (total - shown));
    return {top, top + size};
}

void DrumLaneScrollBar::paint(juce::Graphics& g) {
    const auto at = thumb();
    getLookAndFeel().drawScrollbar(g, *this, 0, 0, getWidth(), getHeight(), true, at.getStart(), at.getLength(),
                                   isMouseOver(), dragging_);
}

// A press on the thumb drags it; above or below it pages.
void DrumLaneScrollBar::mouseDown(const juce::MouseEvent& e) {
    const auto at = thumb();
    dragStart_ = getCurrentRangeStart();
    dragging_ = at.contains(e.y);
    if (!dragging_)
        moveScrollbarInPages(e.y < at.getStart() ? -1 : 1, juce::sendNotificationSync);
    repaint();
}

void DrumLaneScrollBar::mouseDrag(const juce::MouseEvent& e) {
    const int travel = getHeight() - thumb().getLength();
    if (!dragging_ || travel <= 0)
        return;
    const double hidden = getRangeLimit().getLength() - getCurrentRange().getLength();
    setCurrentRangeStart(dragStart_ + e.getDistanceFromDragStartY() * hidden / travel, juce::sendNotificationSync);
}

void DrumLaneScrollBar::mouseUp(const juce::MouseEvent&) {
    dragging_ = false;
    repaint();
}

DrumLaneScroller::DrumLaneScroller() {
    setComponentID("drumLaneScroller");
    // The gaps beside the lanes are theirs: the window itself takes no clicks.
    setInterceptsMouseClicks(false, true);
    bar_.setAutoHide(false); // shown and hidden here, with the app's fade
    bar_.addListener(this);
    bar_.setVisible(false); // off until there is more, so its first showing fades too
    addChildComponent(bar_);
    bar_.setAlwaysOnTop(true);
}

DrumLaneScroller::~DrumLaneScroller() {
    bar_.removeListener(this);
    revealAnim_.stop(vblank_);
}

void DrumLaneScroller::addLane(juce::Component& lane, const juce::String& name) {
    addChildComponent(lane);
    lanes_.push_back({&lane, name, 0});
}

int DrumLaneScroller::contentHeight() const noexcept {
    int total = 0;
    for (const auto& entry : lanes_)
        total += entry.height;
    return total;
}

int DrumLaneScroller::getMaxScrollOffset() const noexcept { return std::max(0, contentHeight() - getHeight()); }

void DrumLaneScroller::setLaneHeights(const std::vector<int>& heights) {
    for (size_t i = 0; i < lanes_.size() && i < heights.size(); ++i)
        lanes_[i].height = heights[i];
    place();
}

void DrumLaneScroller::place() {
    const int maxOffset = getMaxScrollOffset();
    scroll_ = juce::jlimit(0.0, static_cast<double>(maxOffset), scroll_);
    int y = -getScrollOffset();
    for (auto& entry : lanes_) {
        entry.lane->setBounds(0, y, getWidth(), entry.height);
        entry.lane->setVisible(entry.height > 0); // scrolled out lanes stay visible, so the keys still reach them
        y += entry.height;
    }
    const bool more = maxOffset > 0 && getHeight() > 0;
    if (more) {
        const int width = juce::jmax(4, getLookAndFeel().getDefaultScrollbarWidth());
        bar_.setBounds(std::max(0, gutterWidth_ - width), 0, width, getHeight());
        bar_.setRangeLimits(0.0, static_cast<double>(contentHeight()), juce::dontSendNotification);
        bar_.setCurrentRange(scroll_, static_cast<double>(getHeight()), juce::dontSendNotification);
        bar_.repaint();
    }
    barFade_.setShown(more);
}

void DrumLaneScroller::setScrollOffset(double offset) {
    scroll_ = offset;
    place();
}

void DrumLaneScroller::stopMotion() {
    revealAnim_.stop(vblank_);
    opening_ = -1;
}

void DrumLaneScroller::scrollBarMoved(juce::ScrollBar*, double newRangeStart) {
    stopMotion();
    setScrollOffset(newRangeStart);
}

// The offset nearest `from` that shows the lane whole (its top, when the window is shorter than the lane).
double DrumLaneScroller::offsetShowing(int lane, double from) const noexcept {
    int top = 0;
    for (int i = 0; i < lane && i < static_cast<int>(lanes_.size()); ++i)
        top += lanes_[(size_t)i].height;
    const int height = lane >= 0 && lane < static_cast<int>(lanes_.size()) ? lanes_[(size_t)lane].height : 0;
    const double lowest = static_cast<double>(top + height - getHeight()); // the lane's bottom at the window's
    return juce::jlimit(0.0, static_cast<double>(getMaxScrollOffset()),
                        std::min(static_cast<double>(top), std::max(from, lowest)));
}

void DrumLaneScroller::beginOpening(int lane) {
    stopMotion();
    wheel_.stop();
    opening_ = lane;
    openingFrom_ = scroll_;
}

void DrumLaneScroller::followOpening(float t) {
    if (opening_ < 0)
        return;
    const double target = offsetShowing(opening_, openingFrom_);
    setScrollOffset(openingFrom_ + (target - openingFrom_) * static_cast<double>(t));
    if (t >= 1.0f)
        opening_ = -1;
}

void DrumLaneScroller::revealLane(int lane) {
    stopMotion();
    wheel_.stop();
    const double from = scroll_;
    const double to = offsetShowing(lane, from);
    if (to == from)
        return;
    if (!FadeVisibility::canAnimateIn(this)) {
        setScrollOffset(to);
        return;
    }
    revealAnim_.start(
        vblank_, motionMs(kRevealMs, kReducedRevealMs), easeOutCubic,
        [this, from, to](float t) { setScrollOffset(from + (to - from) * static_cast<double>(t)); },
        [this, to] { setScrollOffset(to); });
}

// A lane given the keyboard comes into view. Not on a mouse press: the lane would move under the pointer mid-drag.
void DrumLaneScroller::focusOfChildComponentChanged(FocusChangeType cause) {
    if (cause == focusChangedByMouseClick)
        return;
    for (int i = 0; i < static_cast<int>(lanes_.size()); ++i)
        if (lanes_[(size_t)i].lane->hasKeyboardFocus(true))
            revealLane(i);
}

// A plain vertical wheel over lanes that do not all fit scrolls them. Everything else (Cmd zoom, Shift or a sideways
// swipe, lanes that fit) goes on to the grid as before.
void DrumLaneScroller::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    const bool vertical = std::abs(wheel.deltaY) >= std::abs(wheel.deltaX);
    if (getMaxScrollOffset() == 0 || e.mods.isCommandDown() || e.mods.isShiftDown() || !vertical) {
        wheel_.settle();
        juce::Component::mouseWheelMove(e, wheel);
        return;
    }
    if (e.mods.isAnyMouseButtonDown()) // a ramp is being drawn: the lane stays under the pointer
        return;
    const bool inverted = isScrollInverted != nullptr && isScrollInverted();
    const double amount = static_cast<double>(scrollAmount(wheel.deltaY, inverted)) * kPixelsPerWheelUnit;
    if (amount == 0.0)
        return;
    stopMotion();
    const auto read = [this](int) { return scroll_; };
    const auto scroll = [this](int, double delta) { setScrollOffset(scroll_ + delta); };
    if (!wheel_.route(*this, 1, amount, !wheel.isSmooth && !wheel.isInertial, read, scroll))
        scroll(1, amount);
}

void DrumLaneScroller::addTestModeState(juce::DynamicObject& into) const {
    juce::StringArray inView;
    int y = -getScrollOffset();
    for (const auto& entry : lanes_) {
        if (entry.height > 0 && y >= 0 && y + entry.height <= getHeight())
            inView.add(entry.name);
        y += entry.height;
    }
    into.setProperty("laneScroll", getScrollOffset());
    into.setProperty("laneScrollMax", getMaxScrollOffset());
    into.setProperty("laneViewportHeight", getHeight());
    into.setProperty("lanesInView", inView.joinIntoString(","));
    into.setProperty("gridHeight", gridHeight_);
    into.setProperty("scrollBarShown", barFade_.isShown());
}

} // namespace synth::ui
