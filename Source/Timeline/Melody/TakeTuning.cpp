#include "Timeline/Melody/TakeTuning.h"

#include <algorithm>
#include <cmath>

namespace synth::melody {

// The fraction of a semitone wraps (+0.49 and -0.49 are neighbours), so it is averaged as an angle.
float tuningOffset(const std::vector<CutNote>& notes) {
    constexpr double kTwoPi = 6.283185307179586;
    double x = 0.0, y = 0.0, total = 0.0;
    int count = 0;
    for (const auto& note : notes) {
        const double weight = std::max(0.0, note.endSec - note.startSec);
        if (weight <= 0.0)
            continue;
        const double angle = kTwoPi * ((double)note.midi - std::round((double)note.midi));
        x += weight * std::cos(angle);
        y += weight * std::sin(angle);
        total += weight;
        ++count;
    }
    if (count < kMinTuningNotes)
        return 0.0f;
    const double needed = std::max(kMinTuningAgreement, std::sqrt(kTuningChanceBound / count));
    if (std::hypot(x, y) < needed * total)
        return 0.0f;
    return (float)(std::atan2(y, x) / kTwoPi);
}

int nearestKeyPitch(const MusicalScale& key, float midi) {
    const int semitone = std::clamp((int)std::lround((double)midi), 0, 127);
    int best = semitone;
    double bestDistance = 1.0e9;
    for (int pitch = std::max(0, semitone - 12); pitch <= std::min(127, semitone + 12); ++pitch) {
        const double distance = std::abs((double)pitch - (double)midi);
        if (key.contains(pitch) && distance < bestDistance) {
            best = pitch;
            bestDistance = distance;
        }
    }
    return best;
}

} // namespace synth::melody
