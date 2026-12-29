// EqBodyState.cpp -- reading the state off a body and putting it on the next one.
#include "EqBodyState.h"
#include "UI/ModuleViews/EQWindow.h"

namespace synth::ui {

namespace {
void readFocus(EQWindow& body, EqBodyState& state) {
    using Focus = EqBodyState::Focus;
    auto& strip = body.getStrip();
    const auto has = [](const juce::Component& c) { return c.hasKeyboardFocus(true); };
    if (has(strip.getPowerButton()))
        state.focus = Focus::power;
    else if (has(strip.getSoloButton()))
        state.focus = Focus::solo;
    else if (has(body))
        state.focus = Focus::curve;
    if (state.focus != Focus::curve)
        return;
    for (const int band : strip.getChipBands())
        if (auto* chip = strip.getChip(band); chip != nullptr && has(*chip)) {
            state.focus = Focus::chip;
            state.focusBand = band;
        }
}

juce::Component* controlFor(const EqBodyState& state, EQWindow& body) {
    using Focus = EqBodyState::Focus;
    auto& strip = body.getStrip();
    switch (state.focus) {
    case Focus::chip:
        return strip.getChip(state.focusBand);
    case Focus::power:
        return &strip.getPowerButton();
    case Focus::solo:
        return &strip.getSoloButton();
    case Focus::none:
    case Focus::curve:
        break;
    }
    return nullptr;
}
} // namespace

EqBodyState EqBodyState::of(EQWindow& body) {
    EqBodyState state;
    state.bands = body.getCurve().getSelectedBands();
    state.cursorBand = body.getCurve().getSelectedBand();
    state.response = body.getCurve().drawnResponse();
    readFocus(body, state);
    return state;
}

EqBodyState EqBodyState::forAnotherEq() const {
    EqBodyState next;
    const bool onABand = focus == Focus::chip || focus == Focus::power || focus == Focus::solo;
    next.focus = onABand ? Focus::curve : focus;
    next.response = response;
    return next;
}

void EqBodyState::applyTo(EQWindow& body) const {
    if (!bands.empty())
        body.getCurve().setSelection(bands, cursorBand, cursorBand);
}

void EqBodyState::glideIn(EQWindow& body) const {
    if (response != nullptr)
        body.getCurve().glideFrom(response);
}

void EqBodyState::focusIn(EQWindow& body) const {
    auto* control = controlFor(*this, body);
    if (control == nullptr || !control->isShowing() || !control->isEnabled())
        control = &body.getCurve();
    if (control->isShowing())
        control->grabKeyboardFocus();
}

} // namespace synth::ui
