#include "Timeline/Melody/TakeRefix.h"

#include <algorithm>
#include <cmath>
#include <set>

namespace synth::melody {

namespace {

// Beats that went through a saved project compare with a little room. Velocity is left out: a note played louder by
// hand can still be moved, and keeps its velocity.
bool sameNote(const MelodyNote& a, const MelodyNote& b) {
    constexpr double kBeatTolerance = 1.0e-6;
    return a.pitch == b.pitch && std::abs(a.startBeat - b.startBeat) < kBeatTolerance &&
           std::abs(a.lengthBeats - b.lengthBeats) < kBeatTolerance;
}

// Which clip note each note of the take's current settings is; clip.size() for one the user changed or deleted.
std::vector<std::size_t> untouchedNotes(const std::vector<PlacedNote>& placed,
                                        const std::vector<ClipMelodyNote>& clip) {
    std::vector<std::size_t> found;
    std::vector<bool> used(clip.size(), false);
    for (const auto& p : placed) {
        std::size_t i = 0;
        while (i < clip.size() && (used[i] || clip[i].touched || !sameNote(clip[i].note, p.note)))
            ++i;
        if (i < clip.size())
            used[i] = true;
        found.push_back(i);
    }
    return found;
}

bool shareSource(const PlacedNote& a, const PlacedNote& b) {
    return std::any_of(a.sources.begin(), a.sources.end(), [&](std::size_t source) {
        return std::find(b.sources.begin(), b.sources.end(), source) != b.sources.end();
    });
}

std::vector<PlacedNote> placedWith(const HumTake& take, const TakeFixSettings& settings) {
    HumTake next = take;
    next.settings = settings;
    return placeTake(next);
}

double overlapBeats(const MelodyNote& a, const MelodyNote& b) {
    return std::min(a.startBeat + a.lengthBeats, b.startBeat + b.lengthBeats) - std::max(a.startBeat, b.startBeat);
}

} // namespace

RefixResult refixTake(const HumTake& take, const TakeFixSettings& settings, const std::vector<ClipMelodyNote>& clip) {
    RefixResult result;
    const auto before = placeTake(take);
    const auto onClip = untouchedNotes(before, clip);
    std::set<std::size_t> handEdited; // indices into take.notes
    std::vector<bool> untouched(clip.size(), false);
    int missing = 0;
    for (std::size_t b = 0; b < before.size(); ++b) {
        if (onClip[b] < clip.size()) {
            untouched[onClip[b]] = true;
        } else {
            ++missing;
            handEdited.insert(before[b].sources.begin(), before[b].sources.end());
        }
    }
    for (std::size_t i = 0; i < clip.size(); ++i)
        if (!untouched[i])
            result.keep.push_back(i);
    result.skipped = std::max(missing, (int)result.keep.size());

    const auto isEdited = [&](std::size_t source) { return handEdited.count(source) > 0; };
    std::vector<bool> paired(before.size(), false);
    for (const auto& next : placedWith(take, settings)) {
        if (std::any_of(next.sources.begin(), next.sources.end(), isEdited))
            continue;
        std::size_t b = 0;
        while (b < before.size() && (paired[b] || onClip[b] >= clip.size() || !shareSource(before[b], next)))
            ++b;
        if (b == before.size()) {
            result.fresh.push_back(next.note);
            continue;
        }
        paired[b] = true;
        auto to = next.note;
        if (const int now = clip[onClip[b]].note.velocity; now != before[b].note.velocity)
            to.velocity = now;
        result.moves.push_back({onClip[b], to});
    }
    for (std::size_t b = 0; b < before.size(); ++b)
        if (!paired[b] && onClip[b] < clip.size())
            result.gone.push_back(onClip[b]);
    return result;
}

RefixResult restoreTake(const HumTake& take, const TakeFixSettings& settings, const std::vector<ClipMelodyNote>& clip) {
    // The untouched notes first, by what they were made from; then each edited one goes to the note it covers most.
    const auto before = placeTake(take);
    const auto onClip = untouchedNotes(before, clip);
    const auto after = placedWith(take, settings);
    RefixResult result;
    std::vector<bool> usedClip(clip.size(), false), done(after.size(), false);
    const auto pair = [&](std::size_t c, std::size_t a) {
        usedClip[c] = true;
        done[a] = true;
        result.moves.push_back({c, after[a].note});
    };
    for (std::size_t a = 0; a < after.size(); ++a)
        for (std::size_t b = 0; b < before.size() && !done[a]; ++b)
            if (onClip[b] < clip.size() && !usedClip[onClip[b]] && shareSource(before[b], after[a]))
                pair(onClip[b], a);
    for (std::size_t a = 0; a < after.size(); ++a) {
        if (done[a])
            continue;
        std::size_t best = clip.size();
        double most = 0.0;
        for (std::size_t c = 0; c < clip.size(); ++c) {
            const double shared = overlapBeats(clip[c].note, after[a].note);
            if (!usedClip[c] && !clip[c].touched && shared > most) {
                best = c;
                most = shared;
            }
        }
        if (best < clip.size())
            pair(best, a);
        else
            result.fresh.push_back(after[a].note);
    }
    for (std::size_t c = 0; c < clip.size(); ++c)
        if (!usedClip[c])
            result.gone.push_back(c);
    return result;
}

} // namespace synth::melody
