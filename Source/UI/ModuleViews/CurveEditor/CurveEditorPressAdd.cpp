// CurveEditorComponent -- the add on the second press of a double-click: the press opens the gesture, puts the dot in
// and holds it, so a drag moves it and the release closes the one undo step. The class is declared in
// CurveEditorComponent.h.

#include "CurveEditorComponent.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"

namespace synth::ui {

// `e` landed on neither a dot nor a bend handle. The drag starts only after the insert, so the owner sees an add (which
// glides in) and not a point edit already in progress; an owner that puts its model back during the insert (a read-only
// curve) has ended the gesture, and nothing is held then.
bool CurveEditorComponent::addPointOnPress(const juce::MouseEvent& e) {
    jassert(onEmptyDoubleClick == nullptr || takesEmptyDoubleClick != nullptr); // set together, or both would act
    if (!doubleClick_->isSecondPress() || draw_.getPen().has_value() ||
        (takesEmptyDoubleClick && takesEmptyDoubleClick(e)))
        return false;
    if (model_.getMode() != CurveMode::Free || model_.getNumNodes() >= CurveModel::kMaxNodes)
        return false;

    const double range = currentGeometry().getVisibleRange();
    beginGesture();
    gestureActive_ = true;
    const int index = insertPointAt(e.position, e.mods.isShiftDown());
    doubleClick_->added();
    if (!gestureActive_ || index < 0)
        return true;
    dragKind_ = DragKind::Node;
    dragIndex_ = index;
    dragFrozenRange_ = range;
    return true;
}

} // namespace synth::ui
