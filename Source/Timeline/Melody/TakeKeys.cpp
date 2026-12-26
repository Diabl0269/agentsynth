#include "Timeline/Melody/TakeKeys.h"

#include "Music/SongKey.h"
#include "Timeline/Melody/TakeTuning.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synth::melody {

std::vector<TakeKey> rankTakeKeys(const std::vector<CutNote>& notes) {
    const float offset = tuningOffset(notes);
    std::array<double, 12> weights{};
    std::vector<int> pitches;
    for (const auto& note : notes) {
        const int pitch = std::clamp((int)std::lround((double)(note.midi - offset)), 0, 127);
        pitches.push_back(pitch);
        weights[(size_t)(pitch % 12)] += std::max(0.0, note.endSec - note.startSec);
    }
    std::vector<TakeKey> result;
    for (const auto& key : rankKeys(weights)) {
        const auto fitting = std::count_if(pitches.begin(), pitches.end(), [&](int p) { return key.contains(p); });
        result.push_back({key, (int)fitting, (int)pitches.size()});
    }
    return result;
}

} // namespace synth::melody
