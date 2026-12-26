#pragma once

#include <juce_core/juce_core.h>

namespace synth::planrejection {

/** Why the engine refused an AI edit, as one plain clause: "it named a module that isn't in this project". Always one
 *  of plainReasons(): nothing of `raw` (ids, field names, file positions) is ever copied into it. */
juce::String plainReason(const juce::String& raw);

/** Every clause plainReason() can answer with. */
juce::StringArray plainReasons();

/** The clause for a message no rule knows. */
inline constexpr const char* kGeneric = "the changes did not fit this project";

/** "Could not apply this edit plan: it named a module that isn't in this project." */
juce::String couldNot(const juce::String& leadIn, const juce::String& raw);

} // namespace synth::planrejection
