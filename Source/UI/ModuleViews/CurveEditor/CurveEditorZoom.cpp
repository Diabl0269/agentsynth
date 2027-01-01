// CurveEditorZoom.cpp -- a CurveEditorComponent that shows a part of its x axis (an editor window's; a card's curve
// leaves the wheel and the pinch to the canvas). PointZoomView moves the view and CurveEditorGeometry maps through it;
// here is what the editor does about a moved view. The class is declared in CurveEditorComponent.h.

#include "CurveEditorComponent.h"
#include "UI/Layout/PointEditing/PointDotSizes.h"
#include "UI/Layout/PointEditing/PointZoomView.h"
#include "UI/Timeline/AutomationLanes/PointReadout/PointValueField.h"
#include <algorithm>

namespace synth::ui {

void CurveEditorComponent::setZoomEnabled(bool enabled) {
    if (zoom_ == nullptr) {
        if (!enabled)
            return;
        zoom_ = std::make_unique<PointZoomView>(
            *this,
            [this] {
                const auto axis = currentGeometry().getAxisArea();
                return PointZoomView::Axis{axis.getX(), axis.getWidth()};
            },
            [this](const PointViewZoom& before) { viewChanged(before); });
    }
    zoom_->setEnabled(enabled);
}

PointViewZoom CurveEditorComponent::getView() const { return zoom_ != nullptr ? zoom_->view() : PointViewZoom{}; }

void CurveEditorComponent::fitView() {
    if (zoom_ != nullptr)
        zoom_->fit();
}

// A dot, a box or a stroke held by the pointer moves the view itself, at its edges only.
bool CurveEditorComponent::pressHoldsTheView() const { return isPointerEditInProgress() || boxSelect_.isActive(); }

void CurveEditorComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (zoom_ == nullptr || !zoom_->isEnabled()) {
        juce::Component::mouseWheelMove(e, wheel);
        return;
    }
    if (!pressHoldsTheView() && !zoom_->wheel(e, wheel))
        juce::Component::mouseWheelMove(e, wheel);
}

void CurveEditorComponent::mouseMagnify(const juce::MouseEvent& e, float scaleFactor) {
    if (zoom_ == nullptr || !zoom_->isEnabled())
        juce::Component::mouseMagnify(e, scaleFactor);
    else if (!pressHoldsTheView())
        zoom_->magnify(e, scaleFactor);
}

// The dot the keys act on stays put while it shows; without one the middle of the view does.
bool CurveEditorComponent::zoomKeyPressed(const juce::KeyPress& key, const ShortcutManager* shortcuts) {
    if (zoom_ == nullptr || !zoom_->isEnabled())
        return false;
    const auto action = pointZoomKeyFor(shortcuts, key);
    if (!action.has_value())
        return false;
    if (pressHoldsTheView())
        return true;
    if (*action == PointZoomKey::fit) {
        zoom_->fit();
        return true;
    }
    const auto& view = zoom_->target();
    double anchor = view.start + view.span * 0.5;
    if (const int cursor = cursorIndex(); cursor >= 0 && cursor < model_.getNumNodes() && !readOnly_) {
        const auto geometry = currentGeometry();
        const auto axis = geometry.getAxisArea();
        const double place = getView().placeFor(geometry.nodePosition(cursor).x, axis.getX(), axis.getWidth());
        if (place >= view.start && place <= view.end())
            anchor = place;
    }
    zoom_->zoomBy(*action == PointZoomKey::in ? PointZoomView::kKeyFactor : 1.0 / PointZoomView::kKeyFactor, anchor);
    return true;
}

// The running glides and a held box are kept in pixels, so they are carried over to the new view here, in one place;
// everything else is asked of the geometry at each paint and hit.
void CurveEditorComponent::viewChanged(const PointViewZoom& before) {
    const auto now = getView();
    const auto axis = currentGeometry().getAxisArea();
    const auto moved = [&](float x) { return (float)before.rebased(x, now, axis.getX(), axis.getWidth()); };
    for (auto& point : morphFrom_)
        point.x = moved(point.x);
    for (auto& dot : leavingDots_)
        dot.at.x = moved(dot.at.x);
    for (auto& handle : handlesBefore_)
        handle.at.x = moved(handle.at.x);
    const auto stretch = (float)(before.span / now.span);
    pointTween_.mapOffsets(
        [stretch](juce::Point<float> offset) { return juce::Point<float>(offset.x * stretch, offset.y); });
    draw_.viewChanged(moved);
    boxSelect_.setAnchor(
        {juce::roundToInt(now.pixelFor(boxPressPlace_, axis.getX(), axis.getWidth())), boxSelect_.anchor().y});
    if (positionField_ != nullptr && positionField_->isOpen())
        positionField_->close(false); // it stands beside a dot that moved away
    dotSizes_->follow(dotsAtRest());
    if (pointer_.has_value() && !pressHoldsTheView())
        updateHover(*pointer_); // another dot may have come under a still pointer
    repaint();
}

void CurveEditorComponent::revealDot(int index, bool glide) {
    if (zoom_ == nullptr || index < 0 || index >= model_.getNumNodes() || pressHoldsTheView())
        return;
    const auto geometry = currentGeometry();
    const auto axis = geometry.getAxisArea();
    zoom_->reveal(getView().placeFor(geometry.nodePosition(index).x, axis.getX(), axis.getWidth()), glide);
}

// The dots an undo brought back are selected by now; with the same dots as before, the ones that moved count.
void CurveEditorComponent::revealRestored(const CurveModel& before) {
    if (zoom_ == nullptr || getView().isFit())
        return;
    std::vector<int> changed;
    if (before.getNumNodes() == model_.getNumNodes()) {
        for (int i = 0; i < model_.getNumNodes(); ++i)
            if (before.getNode(i).x != model_.getNode(i).x || before.getNode(i).y != model_.getNode(i).y)
                changed.push_back(i);
    } else {
        changed = selection_.selected();
    }
    const auto geometry = currentGeometry();
    const auto axis = geometry.getAxisArea();
    const auto shows = [&](int i) {
        const float x = geometry.nodePosition(i).x;
        return x >= axis.getX() && x <= axis.getRight();
    };
    if (!changed.empty() && std::none_of(changed.begin(), changed.end(), shows))
        revealDot(changed.front(), true);
}

// Past the plot's side a dragged dot or stroke stays at the edge, and the scrolling view brings more of the curve to
// it.
juce::Point<float> CurveEditorComponent::heldInView(juce::Point<float> point) const {
    if (getView().isFit())
        return point;
    const auto axis = currentGeometry().getAxisArea();
    return {juce::jlimit(axis.getX(), juce::jmax(axis.getX(), axis.getRight()), point.x), point.y};
}

void CurveEditorComponent::scrollAtEdge(const juce::MouseEvent& e) {
    if (zoom_ != nullptr)
        zoom_->dragAt(e.position.x, e.mouseDownPosition.x, [this, e] { mouseDrag(e); });
}

} // namespace synth::ui
