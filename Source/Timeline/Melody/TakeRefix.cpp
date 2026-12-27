#include "Timeline/Melody/TakeRefix.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace synth::melody {

namespace {

// Beats that went through a saved project compare with a little room.
bool sameNote(const MelodyNote& a, const MelodyNote& b) {
    constexpr double kBeatTolerance = 1.0e-6;
    return a.pitch == b.pitch && a.velocity == b.velocity && std::abs(a.startBeat - b.startBeat) < kBeatTolerance &&
           std::abs(a.lengthBeats - b.lengthBeats) < kBeatTolerance;
}

} // namespace

RefixResult refixTake(const HumTake& take, const TakeFixSettings& settings, const std::vector<ClipMelodyNote>& clip) {
    RefixResult result;
    std::vector<bool> untouched(clip.size(), false);
    std::set<std::size_t> handEdited; // indices into take.notes
    int missing = 0;
    for (const auto& placed : placeTake(take)) {
        std::size_t i = 0;
        while (i < clip.size() && (untouched[i] || clip[i].touched || !sameNote(clip[i].note, placed.note)))
            ++i;
        if (i < clip.size()) {
            untouched[i] = true;
        } else {
            ++missing;
            handEdited.insert(placed.sources.begin(), placed.sources.end());
        }
    }
    for (std::size_t i = 0; i < clip.size(); ++i)
        if (!untouched[i])
            result.keep.push_back(i);
    result.skipped = std::max(missing, (int)result.keep.size());

    HumTake next = take;
    next.settings = settings;
    for (const auto& placed : placeTake(next))
        if (std::none_of(placed.sources.begin(), placed.sources.end(),
                         [&](std::size_t source) { return handEdited.count(source) > 0; }))
            result.add.push_back(placed.note);
    return result;
}

} // namespace synth::melody
