// MacroIndex.cpp -- reads a Macros knob's number from its parameter id. Its own small header, so a menu that only needs
// the number does not include the card body's whole plan.
#include "MacroIndex.h"
#include "Modules/MacroControlModule.h"

namespace synth {

int macroIndexOf(const juce::String& paramId) {
    if (!paramId.startsWith("macro") || !paramId.substring(5).containsOnly("0123456789") || paramId.length() <= 5)
        return -1;
    const int number = paramId.substring(5).getIntValue();
    return number >= 1 && number <= MacroControlModule::kMaxMacros ? number - 1 : -1;
}

} // namespace synth
