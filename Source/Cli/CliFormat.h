#pragma once

#include <juce_core/juce_core.h>

// CliFormat.h: the server's replies as text a person reads. A reply that is not the expected JSON comes back unchanged,
// and no field is dropped: one this code does not know is printed as compact JSON.
namespace synth::cli {

/** get_patch: one line per module with its parameters, one per cable. */
juce::String formatPatch(const juce::String& text);

/** get_module_catalog with types: each module and its parameters' kinds, ranges and choices. */
juce::String formatModules(const juce::String& text);

/** The `tools` array of tools/list: each tool, its description and its arguments as the server declares them. */
juce::String formatTools(const juce::var& tools);

/** `text` as JSON: itself when it is an object or array, else `{"text": ...}`. */
juce::String asJson(const juce::String& text);

} // namespace synth::cli
