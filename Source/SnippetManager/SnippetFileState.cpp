// SnippetFileState.cpp -- which modules' non-parameter "state" a snippet file may carry.
#include "SnippetManager/SnippetManagerInternal.h"
#include <algorithm>
#include <array>

namespace synth::snippet_detail {

// Each of these reads its state by parsing and clamping it: drawn filter and LFO shapes, a Macros knob's name and
// curve, a macro jack's shape and voice count, a sequencer's pattern. A Sampler, Drum Kit, Wavetable or hosted
// plugin must never join them: their state names a file or a plugin (their audio travels as "sounds" instead).
bool stateIsSafeInSnippetFile(const juce::var& type) {
    static constexpr std::array<const char*, 7> kDataOnly{"Filter",    "LFO",       "Macros",        "Macro In",
                                                          "Macro Out", "Sequencer", "Poly Sequencer"};
    const auto name = type.toString();
    return std::any_of(kDataOnly.begin(), kDataOnly.end(), [&name](const char* safe) { return name == safe; });
}

} // namespace synth::snippet_detail
