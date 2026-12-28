// EQCurveComponent -- the add on the second press of a double-click: the press opens the gesture, switches the band on
// and holds it, so a drag moves it and the release closes the one undo step. The class is declared in
// EQCurveComponent.h.

#include "EQCurveComponent.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"

// `e` landed on no dot. The margin around the plot belongs to the owner when it takes that double-click.
bool EQCurveComponent::addBandOnPress(const juce::MouseEvent& e) {
    if (!doubleClick_->isSecondPress() || (onMarginDoubleClick && !plotArea().contains(e.position)))
        return false;
    const float freqHz = freqAtX(e.position.x);
    if (slotForNewBand(freqHz) < 0)
        return false;
    beginGesture();
    gestureActive = true;
    dragBand = writeNewBand(freqHz, gainAtY(e.position.y), false);
    doubleClick_->added();
    refreshFromModule();
    setSelectedBand(dragBand);
    return true;
}
