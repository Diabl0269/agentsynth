#include "Timeline/Melody/MelodyQuantize.h"

#include "Music/SongKey.h"
#include "Timeline/Melody/TakeFixes.h"
#include "Timeline/Melody/TakeTuning.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace synth::melody {

namespace {

int nearestPitch(float midi) { return std::clamp((int)std::lround((double)midi), 0, 127); }

} // namespace

MusicalScale detectHumKey(const std::vector<CutNote>& notes) {
    const float offset = tuningOffset(notes);
    std::array<double, 12> weights{};
    for (const auto& note : notes)
        weights[(size_t)(nearestPitch(note.midi - offset) % 12)] += std::max(0.0, note.endSec - note.startSec);
    return detectKey(weights).value_or(MusicalScale{});
}

std::vector<MelodyNote> notesToMelody(const std::vector<CutNote>& notes, const MelodyOptions& options,
                                      MusicalScale* usedKey) {
    const HumTake take = makeHumTake(notes, options);
    if (usedKey != nullptr && take.settings.key.has_value())
        *usedKey = *take.settings.key;
    return takeMelody(take);
}

} // namespace synth::melody
