// AutomationLaneEditor -- the add on the second press of a double-click. The new point is held like a grabbed one: it
// is part of the points the lane shows (lanePoints) and reaches the document only on release, at the place it was
// dragged to, so an add and its drag are one edit whoever hosts the lane (a tempo lane writes each edit to the song).
// The class is declared in AutomationLaneEditor.h.

#include "AppUndoManager.h"
#include "AutomationLaneEditor.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"
#include <algorithm>

namespace synth::ui {

// Deletes the point under it. With the Pointer tool the add happened on the second press (beginPressAdd); a tool that
// uses its presses itself (Range, the pen) still adds here.
void AutomationLaneEditor::mouseDoubleClick(const juce::MouseEvent& e) {
    if (doc_ == nullptr || !laneId_.isValid() || doc_->getLane(laneId_) == nullptr)
        return;
    if (doubleClick_->isHandled(e))
        return;
    const auto pos = e.getPosition();
    if (const auto hit = hitTestHandle(pos)) {
        if (tool_ == Tool::Pointer) {
            // A double-click on a point deletes just that point (as Delete does: one undo step, the next point takes
            // the selection); it never adds one. Return types its value instead.
            selection_.setSelection({hit->beat});
            selection_.setCursor(hit->beat);
            deleteSelectedPoints();
            repaint();
        }
        return;
    }

    const double beat = std::max(0.0, snappedBeatAt(viewState_.xToBeat((double)pos.x)));
    const double value = clampValue(yToValue(pos.y));
    const auto laneId = laneId_;
    auto mutate = [this, laneId, beat, value] { doc_->addBreakpoint(laneId, beat, value); };
    if (undoManager_)
        undoManager_->recordTimelineChange(*doc_, mutate);
    else
        mutate();
    repaint();
}

// Pointer tool only, on no point: the stretch box's edges, the flat line and the curve all count as empty here.
bool AutomationLaneEditor::beginPressAdd(const juce::MouseEvent& e) {
    const auto pos = e.getPosition();
    const auto* points = lanePoints();
    if (!doubleClick_->isSecondPress() || points == nullptr || hitTestHandle(pos))
        return false;
    const double beat = std::max(0.0, snappedBeatAt(viewState_.xToBeat((double)pos.x)));
    const bool replaces =
        std::any_of(points->begin(), points->end(), [beat](const LaneBreakpoint& p) { return p.beat == beat; });
    if (!replaces && (int)points->size() >= synth::TimelineDoc::kMaxBreakpointsPerLane)
        return false;

    LaneBreakpoint added;
    added.beat = beat;
    added.value = clampValue(yToValue(pos.y));
    added.tension = 0.0f;
    added.curve = static_cast<int>(synth::BreakpointCurve::Linear);
    auto drawnBefore = lineDrawnFor(*points);
    heldAdd_ = added;
    mergeHeldAdd();
    if (glide_.pointsChanged(pointsWithAdd_))
        morphFrom_ = std::move(drawnBefore);
    selection_.clear();
    grabPoint({added.beat, added.value, added.tension, added.curve});
    doubleClick_->added();
    return true;
}

// The document's points with the held one among them, taken again whenever the document changes under the press.
void AutomationLaneEditor::mergeHeldAdd() {
    const auto* lane = doc_ != nullptr && laneId_.isValid() ? doc_->getLane(laneId_) : nullptr;
    if (heldAdd_ && lane != nullptr)
        pointsWithAdd_ = replacePoints(lane->points, {heldAdd_->beat}, {*heldAdd_});
}

// The lane to draw while a point is held, nullopt when none is.
std::optional<synth::AutomationLane> AutomationLaneEditor::laneWithHeldAdd(const synth::AutomationLane& lane) const {
    if (!heldAdd_)
        return std::nullopt;
    auto with = lane;
    with.points = pointsWithAdd_;
    return with;
}

// The held point was dropped at `at`: from here the document holds it. The glide follows it there, so one still growing
// in goes on growing.
void AutomationLaneEditor::landHeldAdd(const LaneBreakpoint& at) {
    if (!heldAdd_)
        return;
    glide_.pointMoved(heldAdd_->beat, at);
    heldAdd_.reset();
}

// Takes a held add back (Escape): the point shrinks out where it is drawn and nothing was edited.
void AutomationLaneEditor::dropHeldAdd() {
    if (!heldAdd_)
        return;
    const auto* lane = doc_ != nullptr && laneId_.isValid() ? doc_->getLane(laneId_) : nullptr;
    const auto moved = dragMovedPoints();
    auto drawnBefore = lane != nullptr ? lineDrawnFor(shownPoints(*lane)) : std::vector<juce::Point<float>>{};
    const auto beat = heldAdd_->beat;
    landHeldAdd(dragMode_ == DragMode::MoveHandle && !moved.empty() ? moved.front() : *heldAdd_);
    dragMode_ = DragMode::None;
    if (lane != nullptr && glide_.pointsChanged(lane->points))
        morphFrom_ = std::move(drawnBefore);
    if (selection_.contains(beat)) {
        selection_.clear();
        selection_.setCursor(std::nullopt);
    }
    bubble_.hide();
    repaint();
}

} // namespace synth::ui
