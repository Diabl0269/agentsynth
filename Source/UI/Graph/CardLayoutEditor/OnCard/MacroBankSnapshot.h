#pragma once

#include "Modules/ModCurve.h"
#include <juce_core/juce_core.h>
#include <tuple>
#include <vector>

class MacroControlModule;

namespace synth::ui {

/** A Macros module's own editable state (knob count, names, polarity, curves) as an Edit Layout session found it, so
 *  Cancel can put it back. It lives on the module, not in the layout. Message thread only. */
struct MacroBankSnapshot {
    static MacroBankSnapshot capture(const MacroControlModule& bank);
    /** Writes only what differs. */
    void restore(MacroControlModule& bank) const;

    int count = 0;
    std::vector<std::tuple<juce::String, bool, synth::ModCurve>> knobs;
};

} // namespace synth::ui
