// EqTickSwap.h -- what happens to the compared channels when the user edits another channel.
#pragma once

#include <algorithm>
#include <juce_core/juce_core.h>
#include <vector>

namespace synth::ui {

/** Editing the ticked channel `to` puts `from`, the channel edited until now, in its place in `ticks` (the order they
 *  were made in). Nothing changes when the two are one channel, when `to` is not ticked or when either has no channel
 *  (empty). `from` already ticked keeps its own place. */
inline void swapTicksForSwitch(std::vector<juce::String>& ticks, const juce::String& from, const juce::String& to) {
    if (from.isEmpty() || to.isEmpty() || from == to)
        return;
    const auto found = std::find(ticks.begin(), ticks.end(), to);
    if (found == ticks.end())
        return;
    if (std::find(ticks.begin(), ticks.end(), from) != ticks.end())
        ticks.erase(found);
    else
        *found = from;
}

} // namespace synth::ui
