#pragma once

#include <juce_core/juce_core.h>
#include <vector>

namespace synth::snippet_detail {

/** Each macro entry's "parent" index in `macrosList`, -1 for top level, with a bad or cyclic link cleared. */
std::vector<int> readMacroParents(const juce::Array<juce::var>& macrosList);

} // namespace synth::snippet_detail
