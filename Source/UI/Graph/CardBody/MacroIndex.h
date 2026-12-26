#pragma once

#include <juce_core/juce_core.h>

namespace synth {

/** The Macros knob a parameter id names ("macro3" is 2), or -1 for any other id. */
int macroIndexOf(const juce::String& paramId);

} // namespace synth
