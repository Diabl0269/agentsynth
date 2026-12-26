// ClipKeyboardNav.cpp
//
// Pure clip-to-clip navigation over rows of clips; see ClipKeyboardNav.h.

#include "ClipKeyboardNav.h"

#include <algorithm>
#include <cmath>

namespace synth::ui::clipnav {

synth::ClipId firstClipFrom(const Clips& row, double beat) {
    if (row.empty())
        return {};
    const auto at = std::find_if(row.begin(), row.end(), [beat](const auto& clip) { return clip.startBeat >= beat; });
    return at != row.end() ? at->id : row.front().id;
}

synth::ClipId adjacentInRow(const Clips& row, synth::ClipId id, int direction) {
    // Clips stay sorted by (startBeat, id), so the vector order IS the left-to-right order.
    for (std::size_t i = 0; i < row.size(); ++i) {
        if (row[i].id != id)
            continue;
        const auto next = direction < 0 ? (long long)i - 1 : (long long)i + 1;
        if (next < 0 || next >= (long long)row.size())
            return {};
        return row[(std::size_t)next].id;
    }
    return {};
}

synth::ClipId nearestInAdjacentRow(const std::vector<const Clips*>& rows, synth::ClipId id, int direction) {
    if (direction == 0)
        return {};
    const synth::Clip* clip = nullptr;
    long long own = -1;
    for (std::size_t r = 0; r < rows.size() && clip == nullptr; ++r)
        for (const auto& candidate : *rows[r])
            if (candidate.id == id) {
                clip = &candidate;
                own = (long long)r;
            }
    if (clip == nullptr)
        return {};

    const long long step = direction < 0 ? -1 : 1;
    for (long long r = own + step; r >= 0 && r < (long long)rows.size(); r += step) {
        const synth::Clip* best = nullptr;
        double bestDistance = 0.0;
        for (const auto& candidate : *rows[(std::size_t)r]) {
            const double distance = std::abs(candidate.startBeat - clip->startBeat);
            // Sorted by start, so on a tie the earlier clip is seen first and kept.
            if (best == nullptr || distance < bestDistance - 1e-9) {
                best = &candidate;
                bestDistance = distance;
            }
        }
        if (best != nullptr)
            return best->id;
    }
    return {};
}

} // namespace synth::ui::clipnav
