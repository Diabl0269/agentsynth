// ClashPlaces.cpp -- from the levels of a whole-song scan to the bars two channels clash in.
// docs/architecture/channel-listening.md#scanning-the-whole-song.
//
// The detector the live view uses decides what is a clash. Its mark outlives the clash by its one second of fall, and a
// reading near a bar line hears both bars, so either alone would add the bar after (and the one before) to every place.
// A bar therefore needs both: a mark that is up in it, and at the same frequencies a clash in one reading taken wholly
// inside it, with no memory of the readings before.
#include "ClashPlaces.h"

#include "Transport/BarSpan.h"

#include <algorithm>

namespace synth {

namespace {
struct Heard {
    std::int64_t bar = 0;       // from 1; 0 before the first reading
    std::vector<Clash> marked;  // up in this bar, whichever bar they began in
    std::vector<Clash> instant; // in one reading of this bar alone
};

bool overlap(const Clash& a, const Clash& b) noexcept { return a.lowHz < b.highHz && b.lowHz < a.highHz; }

/** The strongest mark that also clashed inside the bar itself, or null. */
const Clash* strongestIn(const Heard& bar) {
    const Clash* best = nullptr;
    for (const auto& mark : bar.marked)
        if ((best == nullptr || mark.strength > best->strength) &&
            std::any_of(bar.instant.begin(), bar.instant.end(), [&](const Clash& now) { return overlap(mark, now); }))
            best = &mark;
    return best;
}

/** False when the window also heard the bar before or after. No window fits in a very short bar: its middle counts. */
bool heardOnlyBar(const ScanHop& hop, std::int64_t bar, const TempoMapData& map) {
    const double start = map.beatOfBar(bar - 1), end = map.beatOfBar(bar);
    if (map.secondsFromBeat(end) - map.secondsFromBeat(start) < hop.windowSeconds + hop.stepSeconds)
        return true;
    return hop.startBeat >= start - bars::kOnLine && hop.endBeat <= end + bars::kOnLine;
}

void addBar(std::vector<ClashPlace>& places, const Heard& bar, const TempoMapData& map) {
    const auto* clash = strongestIn(bar);
    if (clash == nullptr)
        return;
    if (places.empty() || places.back().lastBar + 1 != bar.bar)
        places.push_back({bar.bar, bar.bar, map.beatOfBar(bar.bar - 1), 0.0, 0.0f, 0.0f});
    auto& place = places.back();
    place.lastBar = bar.bar;
    place.endBeat = map.beatOfBar(bar.bar);
    if (clash->strength > place.strength) {
        place.strength = clash->strength;
        place.frequencyHz = clash->frequencyHz;
    }
}
} // namespace

std::vector<ClashPlace> findClashPlaces(const std::vector<BandLevels>& edited, const std::vector<BandLevels>& other,
                                        const std::vector<ScanHop>& hops, const TempoMapData& map,
                                        const ClashSettings& settings) {
    std::vector<ClashPlace> places;
    ClashState state;
    Heard bar;
    const auto count = std::min({edited.size(), other.size(), hops.size()});
    for (std::size_t i = 0; i < count; ++i) {
        const auto& hop = hops[i];
        const auto number = bars::numberAt(&map, hop.centreBeat);
        if (number != bar.bar) {
            addBar(places, bar, map);
            bar = {number, {}, {}};
        }
        if (heardOnlyBar(hop, number, map)) {
            // The state's own peaks, so "loud" means the same; no strength, so nothing but this reading is in it.
            ClashState fresh;
            fresh.editedPeakDb = state.editedPeakDb;
            fresh.otherPeakDb = state.otherPeakDb;
            auto instantly = settings;
            instantly.riseSeconds = instantly.fallSeconds = 1.0e-9;
            const auto now = stepClashes(fresh, edited[i], other[i], hop.stepSeconds, instantly).clashes;
            bar.instant.insert(bar.instant.end(), now.begin(), now.end());
        }
        auto step = stepClashes(state, edited[i], other[i], hop.stepSeconds, settings);
        state = step.state;
        bar.marked.insert(bar.marked.end(), step.clashes.begin(), step.clashes.end());
    }
    addBar(places, bar, map);
    return places;
}

} // namespace synth
