#include "ZeroCrossing.h"

#include <algorithm>

namespace synth {

namespace {
float sumAt(const juce::AudioBuffer<float>& samples, int index) {
    float sum = 0.0f;
    for (int channel = 0; channel < samples.getNumChannels(); ++channel)
        sum += samples.getSample(channel, index);
    return sum;
}

bool crossesAt(const juce::AudioBuffer<float>& samples, int index) {
    const float here = sumAt(samples, index);
    if (here == 0.0f)
        return true;
    return index > 0 && sumAt(samples, index - 1) * here < 0.0f;
}
} // namespace

std::optional<int> nearestZeroCrossing(const juce::AudioBuffer<float>& samples, int target, int radius, int first,
                                       int last) {
    first = std::max(first, 0);
    last = std::min(last, samples.getNumSamples() - 1);
    for (int away = 0; away <= radius; ++away)
        for (const int index : {target - away, target + away})
            if (index >= first && index <= last && crossesAt(samples, index))
                return index;
    return std::nullopt;
}

} // namespace synth
