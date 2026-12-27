#pragma once

#include <juce_core/juce_core.h>
#include <vector>

class MacroControlModule;

namespace synth::ui {

/** A Macros module's own editable state (knob count, names, polarity, curves) as an Edit Layout session found it, so
 *  Cancel can put it back. It lives on the module, not in the layout. Message thread only. */
struct MacroBankSnapshot {
    MacroBankSnapshot();
    MacroBankSnapshot(const MacroBankSnapshot&);
    MacroBankSnapshot(MacroBankSnapshot&&) noexcept;
    MacroBankSnapshot& operator=(const MacroBankSnapshot&);
    MacroBankSnapshot& operator=(MacroBankSnapshot&&) noexcept;
    ~MacroBankSnapshot();

    static MacroBankSnapshot capture(const MacroControlModule& bank);
    /** Writes only what differs. */
    void restore(MacroControlModule& bank) const;

    int count = 0;
    struct Knob; // name, polarity and curve: defined in the .cpp, so this header does not carry ModCurve.h along
    std::vector<Knob> knobs;
};

} // namespace synth::ui
