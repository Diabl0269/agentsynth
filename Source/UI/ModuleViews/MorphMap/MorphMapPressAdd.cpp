// MorphMap -- the add on the second press of a double-click: the press opens the gesture, asks the owner for a dot and
// holds it, so a drag moves it and the release closes the one undo step. The class is declared in MorphMap.h.

#include "MorphMap.h"
#include "MorphMapInternal.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"

namespace synth::ui {

// `e` landed on no dot, no cursor and no strip in use. The new dot's stop takes the keys, so Delete removes it at once.
bool MorphMap::addDotOnPress(const juce::MouseEvent& e) {
    if (!onAddAt || !doubleClick_->isSecondPress() || stripAt(e.position) != Axis::None)
        return false;
    const int before = (int)dots_.size();
    const auto at = toMap(e.position);
    dragGesture_ = Gesture::Dot;
    if (onGestureStart)
        onGestureStart(dragGesture_);
    onAddAt(at.x, at.y);
    if ((int)dots_.size() <= before || selected_ < 0 || selected_ >= (int)dotStops_.size()) {
        if (onGestureEnd)
            onGestureEnd(dragGesture_);
        return false; // the list is full
    }
    doubleClick_->added();
    gestureOpen_ = true;
    dragMoved_ = true;
    drag_ = Drag::Dot;
    dragIndex_ = selected_;
    grabOffset_ = getDotCentre(dragIndex_) - e.position;
    takeFocus(*dotStops_[(size_t)dragIndex_]);
    showReadout(ReadoutFor::Dot, dragIndex_);
    return true;
}

} // namespace synth::ui
