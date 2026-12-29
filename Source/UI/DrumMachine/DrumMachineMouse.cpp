// DrumMachineComponent: the mouse. A press on an empty cell starts an add stroke (DrumMachineStroke.cpp); a press on a
// hit waits to see what it is: released in place it removes the hit (Shift: toggles its accent), dragged sideways it
// starts a remove stroke, dragged up or down it sets the loudness, previewed on screen and committed once on release.
// With Cmd a press selects instead (DrumMachineSelection.cpp), with Option it copies (DrumMachineClipboard.cpp).

#include "DrumMachineComponent.h"
#include "UI/Timeline/EdgeScrollTimer.h"

#include "UI/Layout/PointerState.h"
#include <algorithm>
#include <cmath>

namespace synth::ui {

int DrumMachineComponent::getCellVelocity(int row, int step) const {
    const int pitch = getLanePitch(row);
    if (pitch < 0 || ghostSourceStep(row, step) >= 0)
        return 0; // a cell past the drum's end holds no hit of its own, whatever notes are stored there
    if (gesture_.kind == Gesture::Kind::Stroke && gesture_.strokeKeys.count(drumgrid::cellKey(pitch, step)) > 0)
        return gesture_.erase ? 0 : gesture_.strokeVelocity;
    return shownHits(pitch, step).velocity;
}

void DrumMachineComponent::mouseDown(const juce::MouseEvent& e) {
    grabKeyboardFocus();
    wheel_.stop(); // the press takes the cell under it, so the view stands still from here
    edgeScroll_->press(e.getPosition());
    if (!clipId_.isValid())
        return;
    if (e.mods.isPopupMenu()) {
        if (const auto cell = cellAt(e.getPosition())) {
            focus_ = *cell;
            repaint();
        }
        return;
    }
    if (const int edgeRow = edgeHandleRowAt(e.getPosition()); edgeRow >= 0) {
        beginEdgeDrag(edgeRow);
        repaint();
        return;
    }
    const auto cell = cellAt(e.getPosition());
    if (!cell)
        return;
    focus_ = *cell;
    const int pitch = getLanePitch(cell->row);
    if (pitch >= 0 && e.mods.isCommandDown()) {
        beginBoxSelect(*cell, e.getPosition(), e.mods.isShiftDown());
        repaint();
        return;
    }
    const auto key = drumgrid::cellKey(pitch, cell->step);
    const bool holdsHit = ghostSourceStep(cell->row, cell->step) < 0 && cells_.count(key) > 0;
    if (pitch >= 0 && e.mods.isAltDown() && (holdsHit || isCellSelected(cell->row, cell->step))) {
        beginCopyDrag(*cell, e.getPosition());
        repaint();
        return;
    }
    clearSelection();
    // A click past the drum's end is ignored: the cell repeats the pattern and has no hit of its own to add or remove.
    if (pitch < 0 || ghostSourceStep(cell->row, cell->step) >= 0)
        return;
    const bool occupied = cells_.count(drumgrid::cellKey(pitch, cell->step)) > 0;
    if (!occupied) {
        beginStroke(*cell, false, e.mods.isShiftDown() ? drumgrid::kAccentVelocity : drumgrid::kNewHitVelocity,
                    e.position);
        return;
    }
    gesture_ = {};
    gesture_.kind = Gesture::Kind::PendingHit;
    gesture_.cell = *cell;
    gesture_.pitch = pitch;
    gesture_.startVelocity = getCellVelocity(cell->row, cell->step);
    gesture_.previewVelocity = gesture_.startVelocity;
    gesture_.startY = e.getPosition().y;
    gesture_.startX = e.getPosition().x;
    gesture_.lastPos = e.position;
    gesture_.shift = e.mods.isShiftDown();
    repaint();
}

void DrumMachineComponent::mouseDrag(const juce::MouseEvent& e) {
    if (gesture_.kind == Gesture::Kind::None)
        return;
    if (gesture_.kind == Gesture::Kind::EdgeDrag) {
        dragEdgeTo(e.position.x);
        trackGridDrag(e.getPosition());
        return;
    }
    if (gesture_.kind == Gesture::Kind::Stroke) {
        extendStroke(e.position);
        trackGridDrag(e.getPosition());
        return;
    }
    if (gesture_.kind == Gesture::Kind::BoxSelect || gesture_.kind == Gesture::Kind::CopyDrag) {
        if (gesture_.kind == Gesture::Kind::BoxSelect)
            updateBoxSelect(e.getPosition());
        else
            updateCopyDrag(e.getPosition());
        trackGridDrag(e.getPosition());
        return;
    }
    const int dy = gesture_.startY - e.getPosition().y; // up is louder
    if (gesture_.kind == Gesture::Kind::PendingHit) {
        // The first few pixels decide: sideways removes the hits the pointer passes, up or down sets the loudness.
        const int dx = e.getPosition().x - gesture_.startX;
        if (std::max(std::abs(dx), std::abs(dy)) < kVelocityDragThresholdPx)
            return;
        if (std::abs(dx) > std::abs(dy)) {
            const auto first = gesture_.cell;
            const auto start = gesture_.lastPos;
            beginStroke(first, true, 0, start);
            extendStroke(e.position);
            trackGridDrag(e.getPosition());
            return;
        }
        gesture_.kind = Gesture::Kind::Velocity;
        forgetVelocityGlides(drumgrid::cellKey(gesture_.pitch, gesture_.cell.step)); // a drag never eases
    }
    const auto held = cells_.find(drumgrid::cellKey(gesture_.pitch, gesture_.cell.step));
    if (held == cells_.end())
        return;
    const int velocity = drumgrid::reachableLoudest(
        held->second, gesture_.startVelocity + static_cast<int>(std::lround(dy * kVelocityPerPixel)));
    if (velocity == gesture_.previewVelocity)
        return;
    gesture_.previewVelocity = velocity;
    linkGridDragToLane();
    repaint(gridRegion()); // the cell and the repeats of it past its drum's end
}

void DrumMachineComponent::mouseUp(const juce::MouseEvent&) { endGesture(true); }

// Commits (or, with `commit` false, drops) the gesture in flight; a velocity drag becomes one undo step here.
void DrumMachineComponent::endGesture(bool commit) {
    stopEdgeScroll();
    const auto gesture = gesture_;
    gesture_ = {};
    linkGridDragToLane();
    if (gesture.kind == Gesture::Kind::None)
        return;
    if (gesture.kind == Gesture::Kind::EdgeDrag) {
        // One undo step with exactly the length the drag showed; the preview goes after the commit so nothing flickers.
        if (commit && gesture.previewLength)
            setRowLength(gesture.pitch, *gesture.previewLength);
        setRowPreview(gesture.pitch, std::nullopt);
        updateEdgeHover(synth::ui::pointerIn(*this));
        repaint();
        return;
    }
    if (gesture.kind == Gesture::Kind::Stroke) {
        if (commit)
            commitStroke(gesture);
        else
            cancelStroke(gesture);
        return;
    }
    if (gesture.kind == Gesture::Kind::BoxSelect) {
        endBoxSelect(gesture, commit);
        return;
    }
    if (gesture.kind == Gesture::Kind::CopyDrag) {
        endCopyDrag(gesture, commit);
        return;
    }
    if (!commit) {
        repaint();
        return;
    }
    if (gesture.kind == Gesture::Kind::PendingHit) {
        if (gesture.shift)
            toggleAccent(gesture.pitch, gesture.cell.step);
        else
            removeHits(gesture.pitch, gesture.cell.step);
        return;
    }
    if (gesture.previewVelocity != gesture.startVelocity) {
        setCellVelocity(gesture.pitch, gesture.cell.step, gesture.previewVelocity);
        hearEdit(gesture.pitch, gesture.previewVelocity);
    } else {
        repaint();
    }
}

} // namespace synth::ui
