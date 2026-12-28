#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace synth::snippet_detail {

/** Each macro entry's "parent" index in `macrosList`, -1 for top level, with a bad or cyclic link cleared. */
std::vector<int> readMacroParents(const juce::Array<juce::var>& macrosList);

/** Whether a snippet file may carry the "state" of a module of this type: true only when the module reads it as
 *  clamped data, never as a file, plugin or other resource name, since the apply that reads it is trusted. */
bool stateIsSafeInSnippetFile(const juce::var& type);

} // namespace synth::snippet_detail
