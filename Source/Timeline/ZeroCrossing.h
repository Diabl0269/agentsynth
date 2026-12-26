#pragma once

// Where audio crosses zero, so that a cut made there does not click. Pure; the audio clip editor uses it for a
// selection dragged with snap off (docs/timeline/clips.md "Selecting a part"). Any number of channels is judged by
// their sum (the mid): one cut goes through all of them, so there is one crossing to find. Sound that is the exact
// opposite in left and right sums to nothing and is treated as silence.

#include <juce_audio_basics/juce_audio_basics.h>
#include <optional>

namespace synth {

/** The sample index nearest `target`, at most `radius` away and inside [first, last] and `samples`, at which the sum
 *  of the channels is zero or has changed sign since the sample before. Empty when there is none. Silence is zero
 *  everywhere, so `target` itself comes back. Of two equally near, the earlier. */
std::optional<int> nearestZeroCrossing(const juce::AudioBuffer<float>& samples, int target, int radius, int first,
                                       int last);

} // namespace synth
