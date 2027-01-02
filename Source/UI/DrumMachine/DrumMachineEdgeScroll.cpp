// DrumMachineComponent: a drag follows the view. A paint stroke or a drum's end edge held in the grid's left or right
// edge zone, or a ramp across a lane under the grid held at that lane's edge, scrolls the grid's own view sideways at
// the clip lanes' pace (EdgeScrollTimer, faster nearer the edge, one eased step a display frame); a stroke held at the
// top or bottom of the grid also scrolls the rows. Each frame re-derives the drag from the still pointer against the
// scrolled view: the stroke and the ramp reach the cells and hits that scrolled in under the pointer, and the edge
// stays under it. The loudness drag on one hit only changes a value and never scrolls. Release and Esc stop it
// (endGesture, DrumHitLane::endGesture). docs/timeline/drum-machine.md.

#include "DrumMachineComponent.h"
#include "UI/Timeline/EdgeScrollTimer.h"

#include "UI/Timeline/EdgeAutoScroll.h"
#include <cmath>

namespace synth::ui {

bool DrumMachineComponent::gridDragFollows() const noexcept {
    const bool selecting = gesture_.kind == Gesture::Kind::BoxSelect || gesture_.kind == Gesture::Kind::CopyDrag;
    return gesture_.kind == Gesture::Kind::EdgeDrag || gesture_.kind == Gesture::Kind::Stroke ||
           (selecting && gesture_.moved);
}

// The raw pointer, not the stroke's (which is clamped inside the grid), so a pointer past the edge scrolls at full
// speed.
void DrumMachineComponent::trackGridDrag(juce::Point<int> pointer) {
    edgeLane_ = nullptr;
    if (host_ != nullptr)
        return; // a page is whole on the card: there is nothing past its edge to scroll to
    edgeScroll_->track(gridDragFollows(), pointer, gridRegion(), gesture_.kind != Gesture::Kind::EdgeDrag);
}

void DrumMachineComponent::trackLaneDrag(DrumHitLane& lane, juce::Point<int> pointer, juce::Point<int> press) {
    if (host_ != nullptr)
        return;
    edgeLane_ = &lane;
    edgeScroll_->press(getLocalPoint(&lane, press));
    const auto bars = getLocalArea(&lane, lane.getLocalBounds()).withTrimmedLeft(kLabelColumnWidth);
    edgeScroll_->track(lane.isDragging(), getLocalPoint(&lane, pointer), bars);
}

void DrumMachineComponent::edgeScrollTick() {
    const bool laneDrag = edgeLane_ != nullptr && edgeLane_->isDragging();
    if (!laneDrag && !gridDragFollows()) {
        stopEdgeScroll();
        return;
    }
    const double rowsPx = laneDrag ? 0.0 : edgeScroll_->verticalStep();
    if (edgeScroll_->horizontalStepPx() == 0.0 && rowsPx == 0.0)
        return; // easing below a pixel: nothing moves this frame
    const double movedX = edgeScroll_->scrollView(view_);
    const double scrollYBefore = scrollY_;
    if (rowsPx != 0.0)
        setScrollY(scrollY_ + rowsPx);
    const double movedY = scrollY_ - scrollYBefore;
    if (rowsPx != 0.0 && movedY == 0.0)
        edgeScroll_->haltVertical(); // at the top or bottom row: a later move starts from rest
    if (movedX == 0.0 && movedY == 0.0)
        return; // pinned at beat 0 and at the top or bottom row: nothing moved, nothing to re-derive
    if (movedX != 0.0)
        notifyViewChanged();
    const auto pointer = edgeScroll_->pointer();
    if (laneDrag) {
        edgeLane_->followScroll(static_cast<int>(std::lround(movedX)), edgeLane_->getLocalPoint(this, pointer));
    } else if (gesture_.kind == Gesture::Kind::EdgeDrag) {
        dragEdgeTo(static_cast<double>(pointer.x));
    } else if (gesture_.kind == Gesture::Kind::BoxSelect) {
        updateBoxSelect(pointer);
    } else if (gesture_.kind == Gesture::Kind::CopyDrag) {
        updateCopyDrag(pointer);
    } else {
        gesture_.lastPos -= juce::Point<float>(static_cast<float>(movedX), static_cast<float>(movedY));
        extendStroke(pointer.toFloat());
    }
    repaint();
}

void DrumMachineComponent::tickEdgeScrollForTest(double dtSeconds) { edgeScroll_->frameForTest(dtSeconds); }

bool DrumMachineComponent::isEdgeScrollRunningForTest() const noexcept { return edgeScroll_->isRunning(); }

void DrumMachineComponent::stopEdgeScroll() {
    edgeScroll_->stop();
    edgeLane_ = nullptr;
}

} // namespace synth::ui
