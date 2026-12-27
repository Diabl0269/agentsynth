// EQCurveSolo.cpp -- how EQCurveComponent auditions bands: the S key, the headphones button and the Option-click start
// and end a solo, the selection carries it along, and the curve that started it ends it. The look of a soloed dot is
// EQCurveGlide.cpp (the ease) and EQCurvePaint.cpp (the drawing). EQCurveComponent is declared in EQCurveComponent.h.

#include "EQCurveComponent.h"
#include <algorithm>

using Module = ParametricEQModule;

// The selected bands that sound; the ones that are off have no region to hear.
std::uint32_t EQCurveComponent::soloableSelection() const {
    std::uint32_t bands = 0;
    for (const int band : getSelectedBands())
        if (eqModule.isBandEnabled(band))
            bands |= Module::bandBit(band);
    return bands;
}

bool EQCurveComponent::isSelectionSoloed() const {
    const auto& picked = getSelectedBands();
    return std::any_of(picked.begin(), picked.end(), [this](int band) { return isBandSoloed(band); });
}

// The module keeps one solo for all the curves on it; `ownsSolo_` marks the one this curve started, which is the only
// one it ends on its own (Escape, a selection that has no band to follow, its destruction).
void EQCurveComponent::startSolo(std::uint32_t bands) {
    if (bands == 0)
        return;
    eqModule.setSoloBands(bands);
    ownsSolo_ = true;
    ownedSolo_ = bands;
    syncSolo();
}

void EQCurveComponent::endSolo() {
    ownsSolo_ = false;
    eqModule.clearSolo();
    syncSolo();
}

// With nothing to solo the key still ends the solo this curve started.
bool EQCurveComponent::toggleSoloSelection() {
    const auto bands = soloableSelection();
    if (bands == 0) {
        if (!ownsSolo_)
            return false;
        endSolo();
        return true;
    }
    if (eqModule.getSoloBands() == bands)
        endSolo();
    else
        startSolo(bands);
    return true;
}

// A solo this curve started follows a selection that grows, shrinks or loses a band. Picking other bands altogether
// ends it, so the next band is heard in the mix first. A box passes through selections nobody asked for (none, then
// one band at a time), so its result counts once, on release.
void EQCurveComponent::followSelectionSolo() {
    const auto bands = soloableSelection();
    if ((bands & ownedSolo_) == 0)
        endSolo();
    else if (bands != ownedSolo_ || bands != eqModule.getSoloBands())
        startSolo(bands);
}
