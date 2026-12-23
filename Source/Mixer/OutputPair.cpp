// Concern: naming, saving and listing a channel's output pair.
#include "Mixer/OutputPair.h"

namespace synth {

namespace {
juce::String numbers(OutputPair pair) {
    const juce::String start(pair.first + 1);
    return pair.width == 1 ? start : start + "/" + juce::String(pair.first + 2);
}
} // namespace

juce::String outputPairLabel(OutputPair pair) { return pair.isMain() ? juce::String("Main 1/2") : numbers(pair); }

juce::String outputPairStateText(OutputPair pair) { return pair.isMain() ? juce::String("main") : numbers(pair); }

// "3/4" is a pair, "7" a single output. A pair must be two neighbours starting on an odd output (as the menu lists
// them); anything else, and output 1 or 2 alone, reads as Main.
OutputPair parseOutputPair(const juce::String& text) {
    const auto trimmed = text.trim();
    if (trimmed.isEmpty() || !trimmed.containsOnly("0123456789/"))
        return {};
    const int start = trimmed.upToFirstOccurrenceOf("/", false, false).getIntValue();
    if (start < 3)
        return {};
    if (!trimmed.contains("/"))
        return {start - 1, 1};
    const int end = trimmed.fromFirstOccurrenceOf("/", false, false).getIntValue();
    if (end != start + 1 || start % 2 == 0)
        return {};
    return {start - 1, 2};
}

std::vector<OutputPair> outputPairsForDevice(int numOutputs) {
    std::vector<OutputPair> pairs{OutputPair{}};
    int channel = 2;
    for (; channel + 1 < numOutputs; channel += 2)
        pairs.push_back({channel, 2});
    if (channel < numOutputs)
        pairs.push_back({channel, 1});
    return pairs;
}

bool deviceHasOutputPair(OutputPair pair, int numOutputs) {
    return pair.isMain() || (pair.first >= 2 && pair.first + pair.width <= numOutputs);
}

} // namespace synth
