// EQCurveInteraction.cpp -- the gestures of EQCurveComponent: hit testing, adding, removing, dragging and Q changes,
// and the mouse handlers that call them. The curve is declared in EQCurveComponent.h.

#include "EQCurveComponent.h"
#include "EQCurveHoldState.h"
#include "UI/Layout/PointEditing/DoubleClickPress.h"
#include "UI/Layout/PointEditing/PointZoomView.h"

#include <algorithm>
#include <cmath>
#include <utility>
#include <vector>

namespace {
using Module = ParametricEQModule;
} // namespace

// What is seen is what is grabbed: the stack is walked from the top, and the first dot whose painted disc covers the
// point wins. Only off every disc does the nearest centre within the wider grab radius count.
int EQCurveComponent::hitTestBand(juce::Point<float> p) const {
    const auto order = getStackOrder();
    int nearest = -1;
    const float scale = dotScale();
    float nearestDistanceSq = kHitRadius * kHitRadius * scale * scale;
    for (auto it = order.rbegin(); it != order.rend(); ++it) {
        const int b = *it;
        if (!lastBands[(size_t)b].enabled)
            continue;
        const float distanceSq = bandPosition(lastBands[(size_t)b]).getDistanceSquaredFrom(p);
        // 1: half the ring's stroke
        const float disc = (kHandleRadius + kDotActiveGrow * getHaloLook(b) + 1.0f) * scale;
        if (distanceSq <= disc * disc)
            return b;
        if (distanceSq < nearestDistanceSq || (nearest < 0 && distanceSq <= nearestDistanceSq)) {
            nearest = b;
            nearestDistanceSq = distanceSq;
        }
    }
    return nearest;
}

// The slot a band added at `freqHz` takes, -1 when all are on: slots 1-4 keep their home-frequency picking, past four
// the lowest free slot.
int EQCurveComponent::slotForNewBand(float freqHz) const {
    const int home = eqModule.findBandForNewPoint(freqHz);
    return home >= 0 ? home : eqModule.findFreeBand();
}

// Slots 1-4 keep their own types; a slot past them is reused as a Bell. The band's settings are written before it
// switches on, so it never plays its old shape. The caller brackets it and has checked that a slot is free.
int EQCurveComponent::writeNewBand(float freqHz, float gainDb, bool asBell) {
    const int band = slotForNewBand(freqHz);
    if (asBell || eqModule.findBandForNewPoint(freqHz) < 0)
        eqModule.setBandType(band, synth::eq::BandType::Peak);
    eqModule.setBandFreq(band, freqHz);
    eqModule.setBandGain(band, gainDb);
    eqModule.setBandQ(band, Module::kDefaultQ);
    eqModule.resetBandDynamics(band);
    eqModule.setBandEnabled(band, true);
    return band;
}

int EQCurveComponent::addBandAt(float freqHz, float gainDb, bool asBell) {
    if (slotForNewBand(freqHz) < 0)
        return -1;
    beginGesture();
    const int band = writeNewBand(freqHz, gainDb, asBell);
    endGesture();

    // Refresh first: selecting an off band whose cached settings are stale would draw its chip at the old frequency.
    refreshFromModule();
    setSelectedBand(band);
    return band;
}

int EQCurveComponent::addPointAt(juce::Point<float> p) { return addBandAt(freqAtX(p.x), gainAtY(p.y)); }

// For a band placed on one frequency: a home shelf there would turn down everything below or above it too.
int EQCurveComponent::addBellAt(float freqHz) { return addBandAt(freqHz, 0.0f, true); }

int EQCurveComponent::addBandInLargestGap() {
    std::vector<float> logs;
    for (int b = 0; b < Module::kMaxBands; ++b)
        if (lastBands[(size_t)b].enabled)
            logs.push_back(std::log(lastBands[(size_t)b].freqHz));
    std::sort(logs.begin(), logs.end());
    const float lo = std::log(Module::kMinFreq);
    const float hi = std::log(Module::kMaxFreq);
    logs.insert(logs.begin(), lo);
    logs.push_back(hi);

    float bestMid = 0.5f * (lo + hi);
    float bestGap = -1.0f;
    for (size_t i = 1; i < logs.size(); ++i) {
        const float gap = logs[i] - logs[i - 1];
        if (gap > bestGap) {
            bestGap = gap;
            bestMid = 0.5f * (logs[i] + logs[i - 1]);
        }
    }
    return addBandAt(std::exp(bestMid), 0.0f);
}

// The copy takes the original's settings and lands two semitones higher, so it is told apart from it at once. It is
// written before it switches on, like an added band, so it grows in without ever playing a stale shape.
bool EQCurveComponent::duplicateSelectedBand() {
    if (selectedBand < 0 || !eqModule.isBandEnabled(selectedBand))
        return false;
    const int slot = eqModule.findFreeBand();
    if (slot < 0)
        return false;
    const auto source = eqModule.getBandToEdit(selectedBand);
    beginGesture();
    eqModule.setBandType(slot, source.type);
    eqModule.setBandSlope(slot, source.slopeDbPerOct);
    eqModule.setBandFreq(
        slot, juce::jlimit(Module::kMinFreq, Module::kMaxFreq, source.freqHz * std::pow(2.0f, 2.0f / 12.0f)));
    eqModule.setBandGain(slot, source.gainDb);
    eqModule.setBandQ(slot, source.q);
    eqModule.copyBandDynamics(selectedBand, slot);
    eqModule.setBandEnabled(slot, true);
    endGesture();
    refreshFromModule();
    setSelectedBand(slot);
    return true;
}

void EQCurveComponent::removeBand(int band) {
    if (band < 0 || band >= Module::kMaxBands || !eqModule.isBandShown(band))
        return;
    if (eqModule.getSoloBand() == band) {
        ownsSolo_ = false;
        eqModule.clearSolo(); // nothing would be left to hear
    }
    beginGesture();
    eqModule.setBandEnabled(band, false);
    endGesture();
    refreshFromModule();
    if (hold_->selection.contains(band)) { // it leaves the selection; the others stay
        auto rest = hold_->selection.selected();
        rest.erase(std::remove(rest.begin(), rest.end(), band), rest.end());
        if (rest.empty()) {
            selectNextAfterRemoval(band); // the sole selection was deleted: the next chip takes it, as Delete does
        } else {
            const int cursor = selectedBand == band ? rest.back() : selectedBand;
            setSelection(std::move(rest), cursor, cursor);
        }
    }
}

void EQCurveComponent::endGesture() {
    hold_->hands.clear(); // their own undo steps fold into the open one
    if (onGestureEnd)
        onGestureEnd();
}

void EQCurveComponent::holdBand(int band) {
    if (auto& hand = hold_->hands[band]; hand == nullptr)
        hand = eqModule.holdBand(band);
}

std::vector<std::pair<int, juce::Point<float>>> EQCurveComponent::placesToMove(const std::vector<int>& bands) const {
    std::vector<std::pair<int, juce::Point<float>>> out;
    for (const int band : bands) {
        const auto now = eqModule.getBandToEdit(band);
        out.push_back({band, {now.freqHz, now.gainDb}});
    }
    return out;
}

void EQCurveComponent::dragBandTo(int band, juce::Point<float> p) {
    if (band < 0 || band >= Module::kMaxBands)
        return;
    raiseBands({}, band);
    holdBand(band);
    eqModule.setBandFreq(band, freqAtX(p.x));
    eqModule.setBandGain(band, gainAtY(p.y));
    refreshFromModule();
    holdReadout(band);
}

void EQCurveComponent::nudgeBandQ(int band, float amount) {
    if (band < 0 || band >= Module::kMaxBands)
        return;
    raiseBands({}, band);
    const float updated = eqModule.getBandToEdit(band).q * std::pow(2.0f, amount);
    beginGesture();
    holdBand(band);
    eqModule.setBandQ(band, updated);
    endGesture();
    refreshFromModule();
    holdReadout(band);
}

// Every selected band that is on moves, each stopping at its own limit; the dots ease to their new places. A press that
// moves nothing (every band at its end) opens no undo step.
bool EQCurveComponent::nudgeSelectedBand(float octaves, float dbDelta) {
    const auto start = placesToMove(movableSelection());
    bool changes = false;
    for (const auto& [band, place] : start) {
        const float freq = juce::jlimit(Module::kMinFreq, Module::kMaxFreq, place.x * std::pow(2.0f, octaves));
        const float gain = juce::jlimit(-Module::kMaxGainDb, Module::kMaxGainDb, place.y + dbDelta);
        changes = changes || freq != place.x || gain != place.y;
    }
    if (!changes)
        return false;
    beginGesture();
    moveBandsFrom(start, octaves, dbDelta);
    endGesture();
    glideMoves_ = true;
    refreshFromModule();
    glideMoves_ = false;
    return true;
}

void EQCurveComponent::selectBand(int band) {
    if (band < 0 || band >= Module::kMaxBands)
        return;
    if (!eqModule.isBandShown(band)) {
        beginGesture();
        eqModule.setBandEnabled(band, true);
        endGesture();
    }
    setSelectedBand(band);
    refreshFromModule();
}

// True when an enabled band is selected; with none selected, selects the first enabled one. A selected band that is
// switched off stays selected (and the call is false).
bool EQCurveComponent::ensureSelectedBand() {
    if (selectedBand >= 0)
        return eqModule.isBandEnabled(selectedBand);
    for (int b = 0; b < Module::kMaxBands; ++b) {
        if (eqModule.isBandEnabled(b)) {
            setSelectedBand(b);
            return true;
        }
    }
    return false;
}

void EQCurveComponent::refreshFromModule() {
    syncBands(eqModule.getBandSnapshots(), eqModule.getOutputGainDb(), false); // a gesture lands at once
    repaint();
}

bool EQCurveComponent::bandsDiffer(const Module::BandSnapshots& a, const Module::BandSnapshots& b) {
    for (size_t i = 0; i < a.size(); ++i)
        if (a[i].enabled != b[i].enabled || a[i].shown != b[i].shown || a[i].freqHz != b[i].freqHz ||
            a[i].gainDb != b[i].gainDb || a[i].q != b[i].q || a[i].type != b[i].type ||
            a[i].slopeDbPerOct != b[i].slopeDbPerOct)
            return true;
    return false;
}

// Listens to every press inside the scope. A press on a control (a button, a chip, a knob, anything that takes keyboard
// focus) is that control's own, and one on the curve is the curve's; anything else, the card's or window's empty area,
// ends the selection, so keys never move bands nobody is looking at. A right-click opens a menu and keeps it.
class EQCurveComponent::OutsidePress : public juce::MouseListener {
public:
    OutsidePress(EQCurveComponent& curve, juce::Component& scope)
        : curve_(curve)
        , scope_(&scope) {
        scope.addMouseListener(this, true);
    }
    ~OutsidePress() override {
        if (scope_ != nullptr)
            scope_->removeMouseListener(this);
    }

    void mouseDown(const juce::MouseEvent& e) override {
        if (e.mods.isPopupMenu() || curve_.getSelectedBands().empty() || scope_ == nullptr)
            return;
        for (auto* c = e.originalComponent; c != nullptr && c != scope_.getComponent(); c = c->getParentComponent())
            if (c == &curve_ || isControl(*c))
                return;
        curve_.collapseToSelectedBand();
    }

private:
    static bool isControl(juce::Component& c) {
        return c.getWantsKeyboardFocus() || dynamic_cast<juce::Button*>(&c) != nullptr ||
               dynamic_cast<juce::Slider*>(&c) != nullptr || dynamic_cast<juce::ComboBox*>(&c) != nullptr ||
               dynamic_cast<juce::TextEditor*>(&c) != nullptr;
    }

    EQCurveComponent& curve_;
    juce::Component::SafePointer<juce::Component> scope_;
};

// The open chip follows the selected band, never focus or a stray click: an empty click only ends a group, so the band
// keeps its chip open.
void EQCurveComponent::collapseToSelectedBand() {
    if (getSelectedBands().size() > 1)
        setSelectedBand(selectedBand);
}

void EQCurveComponent::deselectOnPressOutside(juce::Component& scope) {
    outsidePress_.reset();
    outsidePress_ = std::make_shared<OutsidePress>(*this, scope);
}

void EQCurveComponent::mouseMove(const juce::MouseEvent& e) {
    const int band = hitTestBand(e.position);
    if (band != hoveredBand) {
        hoveredBand = band;
        setMouseCursor(band >= 0 ? juce::MouseCursor::UpDownLeftRightResizeCursor : juce::MouseCursor::NormalCursor);
        syncReadouts();
        repaint();
    }
}

void EQCurveComponent::mouseExit(const juce::MouseEvent&) {
    if (hoveredBand != -1) {
        hoveredBand = -1;
        setMouseCursor(juce::MouseCursor::NormalCursor);
        syncReadouts();
        repaint();
    }
}

// No undo gesture opens here: a plain click that never turns into a drag would otherwise push an empty undo step.
// beginGesture happens on the first mouseDrag. A right-click on a dot selects it and opens its type menu. A press on
// empty space arms a box (Shift, Cmd or Ctrl keeps the selection); Shift- or Cmd-click on a dot toggles it.
void EQCurveComponent::mouseDown(const juce::MouseEvent& e) {
    struct Resync {
        EQCurveComponent& curve;
        ~Resync() { curve.syncReadouts(); } // the dragged band's readout follows the press, whichever path returns
    } resync{*this};
    doubleClick_->press(e);
    dragBand = hitTestBand(e.position);
    collapseOnRelease_ = false;
    dragStart_.clear();
    const bool additive = e.mods.isShiftDown() || e.mods.isCommandDown() || e.mods.isCtrlDown();
    if (dragBand < 0) {
        if (!e.mods.isPopupMenu() && !addBandOnPress(e)) {
            boxPressPlace_ = (e.position.x - axisArea().getX()) / axisArea().getWidth();
            hold_->box.press(e.getPosition(), additive, hold_->selection.selected());
        }
        return;
    }
    raiseBands({}, dragBand);
    if (e.mods.isAltDown() &&
        !e.mods.isPopupMenu()) { // Option-click auditions the dot (and ends it) instead of dragging
        const int band = std::exchange(dragBand, -1);
        const bool wasSoloed = eqModule.getSoloBand() == band;
        setSelectedBand(band);
        if (wasSoloed)
            endSolo();
        else
            startSolo(band);
        return;
    }
    if (e.mods.isPopupMenu()) {
        const int band = dragBand;
        dragBand = -1;
        setSelectedBand(band);
        showTypeMenuAtDot(band);
        return;
    }
    if (additive) { // add the band to the selection or take it out; nothing moves
        const int band = std::exchange(dragBand, -1);
        auto bands = hold_->selection.selected();
        const auto at = std::find(bands.begin(), bands.end(), band);
        if (at != bands.end()) {
            bands.erase(at);
            const int cursor = band == selectedBand ? (bands.empty() ? -1 : bands.back()) : selectedBand;
            setSelection(std::move(bands), cursor, cursor);
        } else {
            bands.push_back(band);
            setSelection(std::move(bands), band, band);
        }
        return;
    }
    if (hold_->selection.size() > 1 && hold_->selection.contains(dragBand)) { // a drag moves the whole group
        collapseOnRelease_ = true;
        setSelection(hold_->selection.selected(), dragBand, dragBand);
    } else {
        setSelectedBand(dragBand);
    }
    repaint();
}

void EQCurveComponent::mouseDrag(const juce::MouseEvent& e) {
    doubleClick_->drag(e);
    if (dragBand < 0) {
        dragBoxTo(e.position);
        if (hold_->box.isActive())
            scrollAtEdge(e);
        return;
    }
    if (doubleClick_->waitsForDrag())
        return; // the band this press added keeps growing in where it is
    // A click that wobbles a pixel or two is still a click: until the pointer is past the drag threshold a press on one
    // of several selected bands moves nothing and keeps waiting to collapse the group onto that band on release.
    if (!gestureActive && collapseOnRelease_ && !e.mouseWasDraggedSinceMouseDown())
        return;
    if (!gestureActive) {
        beginGesture();
        gestureActive = true;
        collapseOnRelease_ = false;
        std::vector<int> dragged = hold_->selection.selected();
        std::erase_if(dragged, [this](int band) { return !lastBands[(size_t)band].enabled; });
        dragStart_ = placesToMove(dragged);
    }
    if (dragStart_.size() > 1)
        dragSelectionTo(heldInView(e.position));
    else
        dragBandTo(dragBand, heldInView(e.position));
    scrollAtEdge(e);
}

void EQCurveComponent::mouseUp(const juce::MouseEvent&) {
    if (zoom_ != nullptr)
        zoom_->endDrag();
    if (gestureActive) {
        endGesture();
        gestureActive = false;
    }
    if (collapseOnRelease_ && dragBand >= 0) // a click on one of several bands, with no drag, picks just that one
        setSelectedBand(dragBand);
    collapseOnRelease_ = false;
    dragStart_.clear();
    dragBand = -1;
    if (hold_->box.release() == synth::ui::PointBoxGesture::Release::click)
        collapseToSelectedBand();
    syncReadouts();
}

void EQCurveComponent::mouseDoubleClick(const juce::MouseEvent& e) {
    if (doubleClick_->isHandled(e))
        return;
    const int band = hitTestBand(e.position);
    if (band >= 0)
        removeBand(band);
    else if (onMarginDoubleClick && !plotArea().contains(e.position))
        onMarginDoubleClick(e); // the margin around the plot is the card's background, not the curve
}

void EQCurveComponent::mouseWheelMove(const juce::MouseEvent& e, const juce::MouseWheelDetails& wheel) {
    if (zoomFromWheel(e, wheel))
        return;
    int band = hitTestBand(e.position);
    if (band < 0)
        band = selectedBand;
    if (band < 0 || !eqModule.isBandEnabled(band)) {
        Component::mouseWheelMove(e, wheel); // nothing under the cursor: let a parent scroll view have it
        return;
    }
    nudgeBandQ(band, wheel.deltaY * kQScrollSensitivity);
}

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
