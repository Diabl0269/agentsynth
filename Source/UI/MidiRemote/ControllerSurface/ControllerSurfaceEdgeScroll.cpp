// Concern (docs/control/midi-remote-ui.md#surface-centre): the surface follows a drag held at its edge. A marquee or a
// cell (or a group of cells) dragged into the outer band of the surface pans it, faster nearer the edge, on the same
// display-rate pump and speed curve the patch canvas uses (CanvasEdgeScroller, canvasEdgePanTarget); a press inside the
// band pans only once the pointer moves toward that edge (EdgeIntent). The pointer does
// not move while the content does, so after each pan the drag is re-aimed at the still pointer with a synthetic
// mouseDrag through its own handler: the marquee rect grows over what scrolled in, and the cell's content-space delta
// grows, so it keeps moving under the pointer. The release, Esc (until the release) and moving back inward (easing to
// rest over a few frames) stop it; the move is still committed once, on release, by the cell's own onDragEnded.
// docs/layout/layout.md, "Every drag follows the view".

#include "ControllerSurfaceComponent.h"

#include "UI/Graph/CanvasEdgeScroll/CanvasEdgeScroller.h"
#include "UI/Layout/PointerState.h"
#include "UI/Timeline/EdgeAutoScroll.h"

#include <algorithm>

namespace synth::ui {

namespace {

juce::MouseEvent syntheticDragAt(juce::Component& target, juce::Point<float> pos) {
    const auto now = juce::Time::getCurrentTime();
    return juce::MouseEvent(juce::Desktop::getInstance().getMainMouseSource(), pos,
                            synth::ui::currentModifiers().withFlags(juce::ModifierKeys::leftButtonModifier), 0.0f, 0.0f,
                            0.0f, 0.0f, 0.0f, &target, &target, now, pos, now, 1, true);
}

} // namespace

// The press is read from the screen: a dragged cell moves, so a position relative to it would drift.
void ControllerSurfaceComponent::noteEdgePointer(const juce::MouseEvent& event) {
    edgePointer_ = getLocalPoint(event.eventComponent, event.position);
    edgePress_ = getLocalPoint(nullptr, event.getMouseDownScreenPosition());
}

// Never past the content's origin (cells clamp to col/row 0, nothing lives left of or above it) and never past its
// far end; a view already outside that range is left where it is rather than snapped back.
bool ControllerSurfaceComponent::panByForEdgeScroll(juce::Point<float> d) {
    const auto clampAxis = [](float cur, float delta, float viewExtent, float contentExtent) {
        const float lo = std::min(cur, viewExtent - contentExtent);
        const float hi = std::max(cur, 0.0f);
        return std::clamp(cur + delta, lo, hi);
    };
    const float extent = (float)kContentExtent * zoomLevel_;
    const juce::Point<float> next(clampAxis(panOffset_.x, d.x, (float)getWidth(), extent),
                                  clampAxis(panOffset_.y, d.y, (float)getHeight(), extent));
    if (next == panOffset_)
        return false;
    noteUserMovedView();
    panOffset_ = next;
    updateTransform();
    return true;
}

CanvasEdgeScroller& ControllerSurfaceComponent::edgeScroller() {
    if (edgeScroll_ == nullptr)
        edgeScroll_ = std::make_unique<CanvasEdgeScroller>(
            *this, CanvasEdgeScroller::Hooks{[this] { return getLocalBounds(); }, [this] { return edgePointer_; },
                                             [this](juce::Point<float> d) { return panByForEdgeScroll(d); },
                                             [this] {
                                                 return edgeTickForTest_ || synth::ui::isPointerDragging() ||
                                                        synth::ui::currentModifiers().isAnyMouseButtonDown();
                                             }});
    return *edgeScroll_;
}

// Armed once per gesture (every drag event calls it; re-arming would restart the pan from rest), and not again after
// Esc stopped it, until the release.
void ControllerSurfaceComponent::beginMarqueeEdgeScroll() {
    if (edgeScrollStoppedByEscape_ || edgeScroller().isActive())
        return;
    // Only while the press is still a marquee: a synthetic event must never fall through to the pan branch.
    edgeScroller().begin(
        [this] {
            if (marqueeArmed_)
                mouseDrag(syntheticDragAt(*this, edgePointer_));
        },
        nullptr, edgePress_);
}

void ControllerSurfaceComponent::beginCellEdgeScroll(ControllerSurfaceCell& cell) {
    if (edgeScrollStoppedByEscape_ || edgeScroller().isActive())
        return;
    juce::Component::SafePointer<ControllerSurfaceCell> safe(&cell);
    edgeScroller().begin(
        [this, safe] {
            auto* c = safe.getComponent();
            if (c == nullptr)
                return endEdgeScroll(); // a rebuild took the cell away mid-drag
            c->mouseDrag(syntheticDragAt(*c, c->getLocalPoint(this, edgePointer_)));
        },
        nullptr, edgePress_);
}

// The pointer a dragged cell moves by (in content space). Inside the view it is the pointer itself. Past the far
// (right or bottom) edge it is kept where the whole cell stays inside the view: the cell snaps to the nearest whole
// cell, up to half a pitch past the pointer, so the span leaves that much room past the cell's far side. Past the
// near edge it stays at the edge, and the grid's col/row 0 bound holds the cell. The pan still reads the real pointer
// (edgePointer_), so a pointer past the window keeps it running.
juce::Point<int> ControllerSurfaceComponent::keepCellPointerInView(const ControllerSurfaceCell& cell,
                                                                   juce::Point<int> pointer) const {
    const auto drawn = getLocalArea(&cell, cell.getLocalBounds());
    const float scale = cell.getWidth() > 0 ? (float)drawn.getWidth() / (float)cell.getWidth() : 1.0f;
    const int halfPitch = juce::roundToInt((float)ControllerSurfaceCell::kCellPitch * scale * 0.5f);
    const auto grab = (cell.getGrabPoint().toFloat() * scale).roundToInt();
    const auto keep = [halfPitch](int pos, int grabAt, int size, int extent) {
        if (extent <= 0)
            return pos; // a surface with no size yet has no view to keep anything in
        if (pos < extent)
            return std::max(pos, 0); // past the near edge the grid's own col/row 0 bound holds the cell
        const int hi = extent - size + grabAt - halfPitch + 1;
        return hi > 0 ? keepInsideSpan(pos, 0, hi) : extent - 1;
    };
    const juce::Point<int> inView(keep(pointer.x, grab.x, drawn.getWidth(), getWidth()),
                                  keep(pointer.y, grab.y, drawn.getHeight(), getHeight()));
    return content_.getLocalPoint(this, inView);
}

void ControllerSurfaceComponent::endEdgeScroll() {
    if (edgeScroll_ != nullptr)
        edgeScroll_->end();
}

// True when a pan was running and Esc stopped it.
bool ControllerSurfaceComponent::stopEdgeScrollForEscape() {
    if (edgeScroll_ == nullptr || !edgeScroll_->isActive())
        return false;
    edgeScroll_->end();
    edgeScrollStoppedByEscape_ = true;
    return true;
}

void ControllerSurfaceComponent::tickEdgeScrollForTest() {
    if (edgeScroll_ == nullptr)
        return;
    const juce::ScopedValueSetter<bool> held(edgeTickForTest_, true);
    edgeScroll_->tick();
}

bool ControllerSurfaceComponent::isEdgeScrollActiveForTest() const noexcept {
    return edgeScroll_ != nullptr && edgeScroll_->isActive();
}

} // namespace synth::ui
