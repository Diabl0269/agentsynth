#pragma once

#include <juce_core/juce_core.h>
#include <vector>

// OutputPair.h (docs/mixer/output-pairs.md): which physical outputs of the audio interface a mixer channel plays on.
// Main is the first pair, reached through Master; any other pair (3/4, 5/6, ...) or a mono leftover output is fed
// straight from the channel's strip, past Master.
namespace synth {

struct OutputPair {
    int first = 0; ///< the first physical output, counted from 0; 0 is Main
    int width = 2; ///< 2 for a pair, 1 for a single (mono) output

    bool isMain() const noexcept { return first == 0; }
    bool operator==(const OutputPair& other) const noexcept = default;
};

/** What the menu shows: "Main 1/2", "3/4", "7". */
juce::String outputPairLabel(OutputPair pair);
/** What a project saves: "main", "3/4", "7". */
juce::String outputPairStateText(OutputPair pair);
/** Reads outputPairStateText back; anything it cannot read (an old project's missing key included) is Main. */
OutputPair parseOutputPair(const juce::String& text);

/** The outputs a device with `numOutputs` physical outputs offers, Main first, then the pairs after it, then a last
 *  odd output as a mono one. Main is always listed, even for a device with fewer than two outputs. */
std::vector<OutputPair> outputPairsForDevice(int numOutputs);
/** True when a device with `numOutputs` physical outputs has every output of `pair` (Main always). */
bool deviceHasOutputPair(OutputPair pair, int numOutputs);

} // namespace synth
