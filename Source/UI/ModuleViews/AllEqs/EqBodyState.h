// EqBodyState.h -- what the All EQs window carries from one EQWindow body to the next: plain data, never a component.
#pragma once

#include <vector>

class EQWindow;

namespace synth::ui {

struct EqBodyState {
    // The spectrum toggle, Suggest and the edit line are not the body's: they keep their state and focus by themselves.
    enum class Focus { none, curve, chip, power, solo };

    Focus focus = Focus::none;
    /** The band of a focused chip, else -1. */
    int focusBand = -1;
    std::vector<int> bands;
    int cursorBand = -1;

    static EqBodyState of(EQWindow& body);

    /** The same view of another EQ: its bands are other bands, so no selection and no chip comes along. */
    EqBodyState forAnotherEq() const;

    /** Everything but the focus, which a body can only take once its window shows. */
    void applyTo(EQWindow& body) const;
    /** Focuses the matching control of `body`, or its curve when there is none. */
    void focusIn(EQWindow& body) const;
};

} // namespace synth::ui
